/* -*- c++ -*- */
/*
 * Copyright 2026 RFNM.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "source_impl.h"
#include <gnuradio/io_signature.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace gr {
namespace rfnm {

namespace {

// A configuration apply may retune the Data Converter Subsystem (DCS), which is a
// multi-second hard reset of the baseband processor, so every apply (and the sample
// rate setter) gets a generous timeout instead of failing early.
constexpr uint32_t APPLY_TIMEOUT_US = 20000000;

// Timeout of a single RX stream read. Timeouts are normal while the stream ramps up
// after a DCS reclock, so expired reads simply return 0 samples to the scheduler.
constexpr uint32_t READ_TIMEOUT_US = 100000;

const pmt::pmt_t TAG_RX_TIME = pmt::string_to_symbol("rx_time");
const pmt::pmt_t TAG_RX_RATE = pmt::string_to_symbol("rx_rate");
const pmt::pmt_t TAG_RX_FREQ = pmt::string_to_symbol("rx_freq");
const pmt::pmt_t KEY_CHAN = pmt::string_to_symbol("chan");
const pmt::pmt_t KEY_RATE = pmt::string_to_symbol("rate");

void throw_on_fail(rfnm_api_failcode ret, const std::string& what)
{
	if(ret != RFNM_API_OK) {
		throw std::runtime_error("RFNM: " + what + ": " + librfnm::device::failcode_to_string(ret));
	}
}

void parse_dev(const std::string& dev, enum librfnm::transport& transport, std::string& address)
{
	transport = librfnm::TRANSPORT_FIND;
	address.clear();
	if(dev.empty() || dev == "find") {
		return;
	}
	if(dev == "local") {
		transport = librfnm::TRANSPORT_LOCAL;
		return;
	}
	const size_t colon = dev.find(':');
	const std::string head = dev.substr(0, colon == std::string::npos ? dev.size() : colon);
	const std::string tail = (colon == std::string::npos) ? "" : dev.substr(colon + 1);
	if(head == "usb") {
		transport = librfnm::TRANSPORT_USB;
		address = tail;
		return;
	}
	if(head == "eth" || head == "tcp") {
		transport = librfnm::TRANSPORT_TCP;
		address = tail;
		return;
	}
	if(colon == std::string::npos) {
		// a bare string is a USB serial number
		transport = librfnm::TRANSPORT_USB;
		address = dev;
		return;
	}
	throw std::invalid_argument("unknown RFNM device string '" + dev + "', use \"\", \"local\", \"usb[:serial]\", \"eth:<address>\" or a bare USB serial");
}

std::string dev_string(enum librfnm::transport transport, const std::string& address)
{
	switch(transport) {
	case librfnm::TRANSPORT_LOCAL:
		return "local";
	case librfnm::TRANSPORT_USB:
		return address.empty() ? "usb" : ("usb:" + address);
	case librfnm::TRANSPORT_TCP:
		return address.empty() ? "eth" : ("eth:" + address);
	default:
		return address;
	}
}

// board name fields are fixed-size and not guaranteed to be NUL-terminated
std::string board_name(const struct rfnm_dev_hwinfo_bit& board)
{
	return std::string(board.user_readable_name, strnlen(board.user_readable_name, sizeof(board.user_readable_name)));
}

std::vector<uint32_t> normalize_channels(const std::vector<size_t>& channels)
{
	if(channels.empty()) {
		throw std::invalid_argument("RFNM: at least one RX channel must be selected");
	}
	std::vector<uint32_t> out;
	for(const size_t channel : channels) {
		if(channel >= librfnm::MAX_RX_CHANNELS) {
			throw std::invalid_argument("RFNM: RX channel " + std::to_string(channel) + " out of range");
		}
		out.push_back((uint32_t)channel);
	}
	std::sort(out.begin(), out.end());
	out.erase(std::unique(out.begin(), out.end()), out.end());
	return out;
}

} // namespace

source::sptr source::make(const std::string& dev,
	double samp_rate,
	const std::vector<size_t>& channels,
	double freq,
	double gain,
	const std::string& antenna,
	double bandwidth,
	bool dc_offset_auto)
{
	return gnuradio::make_block_sptr<source_impl>(dev, samp_rate, channels, freq, gain, antenna, bandwidth, dc_offset_auto);
}

std::vector<std::string> source::find(const std::string& dev)
{
	enum librfnm::transport transport;
	std::string address;
	parse_dev(dev, transport, address);
	std::vector<std::string> out;
	for(const auto& info : librfnm::device::find(transport, address)) {
		std::string line = dev_string(info.transport, info.address) + "  " + board_name(info.hwinfo.motherboard);
		for(const auto& db : info.hwinfo.daughterboard) {
			if(db.rx_ch_cnt > 0 || db.tx_ch_cnt > 0) {
				line += " + " + board_name(db) + " (" + std::to_string(db.rx_ch_cnt) + " RX, " + std::to_string(db.tx_ch_cnt) + " TX)";
			}
		}
		out.push_back(line);
	}
	return out;
}

source_impl::source_impl(const std::string& dev,
	double samp_rate,
	const std::vector<size_t>& channels,
	double freq,
	double gain,
	const std::string& antenna,
	double bandwidth,
	bool dc_offset_auto)
	: gr::sync_block("rfnm_source",
		  gr::io_signature::make(0, 0, 0),
		  gr::io_signature::make(normalize_channels(channels).size(), normalize_channels(channels).size(), sizeof(gr_complex))),
	  channels_(normalize_channels(channels)),
	  samp_rate_((uint64_t)samp_rate)
{
	if(!(samp_rate > 0.0)) {
		throw std::invalid_argument("RFNM: the sample rate must be positive");
	}
	enum librfnm::transport transport;
	std::string address;
	parse_dev(dev, transport, address);
	device_ = std::make_unique<librfnm::device>(transport, address);
	throw_on_fail(device_->get(librfnm::REQ_ALL), "reading the device status failed");
	// recover from a killed session: stale enabled channels block stream creation
	throw_on_fail(device_->rx_disable_stale_channels(APPLY_TIMEOUT_US), "disabling stale RX channels failed");

	for(const uint32_t channel : channels_) {
		if(channel >= device_->get_rx_channel_count() || !device_->is_rx_channel_available(channel)) {
			throw std::invalid_argument("RFNM: RX channel " + std::to_string(channel) + " is not available, the device has " +
				std::to_string(device_->get_rx_channel_count()) + " RX channel(s)");
		}
		ch_mask_ |= librfnm::channel_flags[channel];
	}
	bw_auto_.assign(channels_.size(), bandwidth <= 0.0);
	dc_auto_.assign(channels_.size(), dc_offset_auto);

	throw_on_fail(device_->set_stream_format(librfnm::STREAM_FORMAT_CF32), "setting the stream format failed");
	throw_on_fail(device_->set_samp_rate(samp_rate_, APPLY_TIMEOUT_US), "setting the sample rate failed (the device synthesizes rates in 1 kHz steps within its reported range)");

	warn_transport_budget();

	const int16_t bw_mhz = (bandwidth <= 0.0) ? auto_bw_mhz() : user_bw_mhz(bandwidth);
	for(size_t port = 0; port < channels_.size(); port++) {
		const uint32_t channel = channels_[port];
		// force the channel off first: a killed session can leave it enabled, and the RX
		// stream refuses to start on an already-active channel
		throw_on_fail(device_->set_rx_channel_status(channel, RFNM_CH_RF_OFF, RFNM_CH_STREAM_AUTO, false), "staging the channel state failed");
		throw_on_fail(device_->set_rx_channel_freq(channel, (int64_t)freq, false), "staging the frequency failed");
		throw_on_fail(device_->set_rx_channel_gain(channel, (int8_t)std::lround(std::clamp(gain, -128.0, 127.0)), false), "staging the gain failed");
		throw_on_fail(device_->set_rx_channel_path(channel, resolve_path(channel, antenna), false), "staging the antenna failed");
		throw_on_fail(device_->set_rx_channel_rfic_lpf_bw(channel, bw_mhz, false), "staging the filter bandwidth failed");
		apply_rx_channel(channel);

		// local copies avoid binding references to members of the packed firmware structs
		const auto* info = device_->get_rx_channel(channel);
		const int64_t actual_freq = info->freq;
		const int actual_gain = info->gain;
		const int gain_lo = info->gain_range.min;
		const int gain_hi = info->gain_range.max;
		const int actual_bw = info->rfic_lpf_bw;
		freq_cache_[port] = actual_freq;
		d_logger->info("channel {}: {} Hz, {} Sps, gain {} dB (range [{}, {}]), filter {} MHz, antenna {}",
			channel, actual_freq, samp_rate_, actual_gain, gain_lo, gain_hi, actual_bw, librfnm::device::rf_path_to_string(info->path));
	}

	message_port_register_in(pmt::mp("cmd"));
	set_msg_handler(pmt::mp("cmd"), [this](const pmt::pmt_t& msg) { handle_cmd(msg); });
}

source_impl::~source_impl()
{
	std::lock_guard<std::mutex> lock(stream_mutex_);
	stop_stream_locked();
}

uint32_t source_impl::ch(size_t port) const
{
	if(port >= channels_.size()) {
		throw std::out_of_range("RFNM: no output port " + std::to_string(port) + ", the block has " + std::to_string(channels_.size()));
	}
	return channels_[port];
}

enum rfnm_rf_path source_impl::resolve_path(uint32_t channel, const std::string& antenna) const
{
	const auto* info = device_->get_rx_channel(channel);
	enum rfnm_rf_path path = info->path_preferred;
	if(!antenna.empty()) {
		path = librfnm::device::string_to_rf_path(antenna);
	}
	bool available = false;
	std::string possible;
	for(const auto& candidate : info->path_possible) {
		if(candidate == RFNM_PATH_NULL) {
			continue;
		}
		if(!possible.empty()) {
			possible += ", ";
		}
		possible += librfnm::device::rf_path_to_string(candidate);
		if(candidate == path) {
			available = true;
		}
	}
	if(!available) {
		throw std::invalid_argument("RFNM: antenna '" + antenna + "' is not available on RX channel " + std::to_string(channel) + ", possible values: " + possible);
	}
	return path;
}

int16_t source_impl::auto_bw_mhz() const
{
	return librfnm::device::suggested_lpf_bw(samp_rate_, &device_->get_hwinfo()->clock);
}

// Hz to the int16 MHz unit the RFIC filter setter takes, saturated instead of wrapping
int16_t source_impl::user_bw_mhz(double bandwidth)
{
	return (int16_t)std::clamp<int64_t>(std::llround(bandwidth / 1e6), 1, INT16_MAX);
}

// samples travel as 24 bits per complex sample; a transport that cannot sustain the
// rate drops packets, which downstream blocks see as gaps in the sample stream
void source_impl::warn_transport_budget() const
{
	const auto* transport_status = device_->get_transport_status();
	const int64_t needed_mbps = (int64_t)((double)samp_rate_ * (double)channels_.size() * 24.0 / 1e6);
	if(transport_status->transport != librfnm::TRANSPORT_LOCAL && needed_mbps > transport_status->theoretical_mbps) {
		d_logger->warn("the requested sample rate needs {} Mbps but the transport supports {} Mbps; expect drops", needed_mbps, transport_status->theoretical_mbps);
	}
}

void source_impl::apply_rx_channel(uint32_t channel)
{
	throw_on_fail(device_->apply(librfnm::rx_channel_apply_flags[channel], true, APPLY_TIMEOUT_US), "applying the channel " + std::to_string(channel) + " configuration failed");
}

// re-check the automatic filter once the sample rate has been committed to the clock
// chain: the pre-start prediction can differ from the hardware's actual ADC rate
void source_impl::retighten_auto_bw()
{
	if(std::none_of(bw_auto_.begin(), bw_auto_.end(), [](bool automatic) { return automatic; })) {
		return;
	}
	if(device_->get(librfnm::REQ_HWINFO) != RFNM_API_OK) {
		return;
	}
	const int16_t suggested = auto_bw_mhz();
	for(size_t port = 0; port < channels_.size(); port++) {
		if(!bw_auto_[port] || device_->get_rx_channel(channels_[port])->rfic_lpf_bw == suggested) {
			continue;
		}
		device_->set_rx_channel_rfic_lpf_bw(channels_[port], suggested, false);
		if(device_->apply(librfnm::rx_channel_apply_flags[channels_[port]], true, APPLY_TIMEOUT_US) == RFNM_API_OK) {
			d_logger->info("channel {} filter adjusted to {} MHz", channels_[port], suggested);
		} else {
			d_logger->warn("channel {} filter adjustment to {} MHz failed", channels_[port], suggested);
		}
	}
}

void source_impl::start_stream_locked()
{
	stream_.reset(device_->rx_stream_create(ch_mask_));
	for(size_t port = 0; port < channels_.size(); port++) {
		stream_->set_auto_dc_offset(dc_auto_[port], librfnm::channel_flags[channels_[port]]);
	}
	const rfnm_api_failcode ret = stream_->start();
	if(ret != RFNM_API_OK) {
		stream_.reset();
		throw_on_fail(ret, "starting the RX stream failed");
	}
	retighten_auto_bw();
	librfnm::health h = {};
	if(device_->get_health(&h) == RFNM_API_OK) {
		last_dropped_ = h.rx_pkts_dropped;
	}
	tags_pending_ = true;
}

void source_impl::stop_stream_locked()
{
	if(stream_) {
		stream_->stop();
		stream_.reset();
	}
}

bool source_impl::start()
{
	std::lock_guard<std::mutex> cfg(config_mutex_);
	std::lock_guard<std::mutex> lock(stream_mutex_);
	start_stream_locked();
	return true;
}

bool source_impl::stop()
{
	std::lock_guard<std::mutex> cfg(config_mutex_);
	std::lock_guard<std::mutex> lock(stream_mutex_);
	stop_stream_locked();
	return true;
}

int source_impl::work(int noutput_items, gr_vector_const_void_star& /*input_items*/, gr_vector_void_star& output_items)
{
	void* buffs[librfnm::MAX_RX_CHANNELS] = {};
	for(size_t port = 0; port < channels_.size(); port++) {
		buffs[port] = output_items[port];
	}
	size_t elems_read = 0;
	uint64_t timestamp_ns = 0;
	rfnm_api_failcode ret;
	{
		std::lock_guard<std::mutex> lock(stream_mutex_);
		if(!stream_) {
			return 0;
		}
		ret = stream_->read(buffs, (size_t)noutput_items, elems_read, timestamp_ns, READ_TIMEOUT_US);
	}

	// drop surveillance from the transport counters - the only trustworthy signal.
	// get_health is a status round trip (get_rx_stream_stats was host-local), so
	// poll at 1 Hz instead of per work() call.
	uint64_t dropped = last_dropped_;
	const auto check_now = std::chrono::steady_clock::now();
	if(check_now - last_drop_check_ > std::chrono::seconds(1)) {
		last_drop_check_ = check_now;
		librfnm::health h = {};
		if(device_->get_health(&h) == RFNM_API_OK) {
			dropped = h.rx_pkts_dropped;
		}
	}
	if(dropped > last_dropped_) {
		const auto now = std::chrono::steady_clock::now();
		if(now - last_drop_log_ > std::chrono::seconds(5)) {
			d_logger->warn("transport dropped {} RX packet(s), {} total since the stream started; the sample stream has a gap", dropped - last_dropped_, dropped);
			last_drop_log_ = now;
		}
		last_dropped_ = dropped;
		tags_pending_ = true; // resynchronize downstream time tracking
	}

	if(ret != RFNM_API_OK && ret != RFNM_API_TIMEOUT && ret != RFNM_API_DQBUF_NO_DATA) {
		d_logger->error("RX stream error: {}; stopping the source", librfnm::device::failcode_to_string(ret));
		return WORK_DONE;
	}

	if(elems_read > 0 && tags_pending_.exchange(false)) {
		const pmt::pmt_t time_val = pmt::make_tuple(pmt::from_uint64(timestamp_ns / 1000000000ull), pmt::from_double((double)(timestamp_ns % 1000000000ull) / 1e9));
		const pmt::pmt_t rate_val = pmt::from_double((double)samp_rate_);
		const pmt::pmt_t srcid = pmt::string_to_symbol(alias());
		for(size_t port = 0; port < channels_.size(); port++) {
			const uint64_t offset = nitems_written(port);
			add_item_tag(port, offset, TAG_RX_TIME, time_val, srcid);
			add_item_tag(port, offset, TAG_RX_RATE, rate_val, srcid);
			add_item_tag(port, offset, TAG_RX_FREQ, pmt::from_double((double)freq_cache_[port].load()), srcid);
		}
	}
	return (int)elems_read;
}

void source_impl::set_samp_rate(double rate)
{
	if(!(rate > 0.0)) {
		throw std::invalid_argument("RFNM: the sample rate must be positive");
	}
	std::lock_guard<std::mutex> cfg(config_mutex_);
	std::lock_guard<std::mutex> lock(stream_mutex_);
	const bool was_running = (bool)stream_;
	stop_stream_locked();
	throw_on_fail(device_->set_samp_rate((uint64_t)rate, APPLY_TIMEOUT_US), "sample rate change failed");
	samp_rate_ = (uint64_t)rate;
	for(size_t port = 0; port < channels_.size(); port++) {
		if(bw_auto_[port]) {
			device_->set_rx_channel_rfic_lpf_bw(channels_[port], auto_bw_mhz(), false);
		}
		// the new rate is committed to the clock chain at the next apply of each channel
		apply_rx_channel(channels_[port]);
	}
	warn_transport_budget();
	if(was_running) {
		start_stream_locked();
	}
	tags_pending_ = true;
}

double source_impl::samp_rate() const
{
	return (double)samp_rate_;
}

void source_impl::set_freq(double freq, size_t port)
{
	std::lock_guard<std::mutex> cfg(config_mutex_);
	const uint32_t channel = ch(port);
	throw_on_fail(device_->set_rx_channel_freq(channel, (int64_t)freq, false), "staging the frequency failed");
	apply_rx_channel(channel);
	const int64_t actual = device_->get_rx_channel(channel)->freq;
	freq_cache_[port] = actual;
	tags_pending_ = true;
	d_logger->debug("channel {} tuned to {} Hz", channel, actual);
}

double source_impl::freq(size_t port) const
{
	ch(port);
	return (double)freq_cache_[port].load();
}

void source_impl::set_gain(double gain, size_t port)
{
	std::lock_guard<std::mutex> cfg(config_mutex_);
	const uint32_t channel = ch(port);
	const int8_t requested = (int8_t)std::lround(std::clamp(gain, -128.0, 127.0));
	throw_on_fail(device_->set_rx_channel_gain(channel, requested, false), "staging the gain failed");
	apply_rx_channel(channel);
	const auto* info = device_->get_rx_channel(channel);
	const int actual = info->gain;
	const int gain_lo = info->gain_range.min;
	const int gain_hi = info->gain_range.max;
	if(actual != requested) {
		d_logger->warn("channel {} gain clamped to {} dB by the device (requested {}, range [{}, {}])", channel, actual, requested, gain_lo, gain_hi);
	}
}

double source_impl::gain(size_t port) const
{
	std::lock_guard<std::mutex> cfg(config_mutex_);
	return (double)device_->get_rx_channel(ch(port))->gain;
}

double source_impl::gain_min(size_t port) const
{
	std::lock_guard<std::mutex> cfg(config_mutex_);
	return (double)device_->get_rx_channel(ch(port))->gain_range.min;
}

double source_impl::gain_max(size_t port) const
{
	std::lock_guard<std::mutex> cfg(config_mutex_);
	return (double)device_->get_rx_channel(ch(port))->gain_range.max;
}

void source_impl::set_antenna(const std::string& antenna, size_t port)
{
	std::lock_guard<std::mutex> cfg(config_mutex_);
	const uint32_t channel = ch(port);
	throw_on_fail(device_->set_rx_channel_path(channel, resolve_path(channel, antenna), false), "staging the antenna failed");
	apply_rx_channel(channel);
}

std::string source_impl::antenna(size_t port) const
{
	std::lock_guard<std::mutex> cfg(config_mutex_);
	return librfnm::device::rf_path_to_string(device_->get_rx_channel(ch(port))->path);
}

std::vector<std::string> source_impl::antennas(size_t port) const
{
	std::lock_guard<std::mutex> cfg(config_mutex_);
	std::vector<std::string> out;
	for(const auto& candidate : device_->get_rx_channel(ch(port))->path_possible) {
		if(candidate != RFNM_PATH_NULL) {
			out.push_back(librfnm::device::rf_path_to_string(candidate));
		}
	}
	return out;
}

void source_impl::set_bandwidth(double bandwidth, size_t port)
{
	std::lock_guard<std::mutex> cfg(config_mutex_);
	const uint32_t channel = ch(port);
	bw_auto_[port] = bandwidth <= 0.0;
	const int16_t bw_mhz = bw_auto_[port] ? auto_bw_mhz() : user_bw_mhz(bandwidth);
	throw_on_fail(device_->set_rx_channel_rfic_lpf_bw(channel, bw_mhz, false), "staging the filter bandwidth failed");
	apply_rx_channel(channel);
}

double source_impl::bandwidth(size_t port) const
{
	std::lock_guard<std::mutex> cfg(config_mutex_);
	return (double)device_->get_rx_channel(ch(port))->rfic_lpf_bw * 1e6;
}

void source_impl::set_dc_offset_auto(bool enabled, size_t port)
{
	std::lock_guard<std::mutex> cfg(config_mutex_);
	std::lock_guard<std::mutex> lock(stream_mutex_);
	const uint32_t channel = ch(port);
	dc_auto_[port] = enabled;
	if(stream_) {
		stream_->set_auto_dc_offset(enabled, librfnm::channel_flags[channel]);
	}
}

void source_impl::set_bias_tee(bool enabled, size_t port)
{
	std::lock_guard<std::mutex> cfg(config_mutex_);
	const uint32_t channel = ch(port);
	throw_on_fail(device_->set_rx_channel_bias_tee(channel, enabled ? RFNM_BIAS_TEE_ON : RFNM_BIAS_TEE_OFF, false), "staging the bias tee failed");
	apply_rx_channel(channel);
}

void source_impl::set_fm_notch(const std::string& mode, size_t port)
{
	std::lock_guard<std::mutex> cfg(config_mutex_);
	const uint32_t channel = ch(port);
	enum rfnm_fm_notch notch;
	if(mode == "auto") {
		notch = RFNM_FM_NOTCH_AUTO;
	} else if(mode == "on") {
		notch = RFNM_FM_NOTCH_ON;
	} else if(mode == "off") {
		notch = RFNM_FM_NOTCH_OFF;
	} else {
		throw std::invalid_argument("RFNM: unknown FM notch mode '" + mode + "', use 'auto', 'on' or 'off'");
	}
	throw_on_fail(device_->set_rx_channel_fm_notch(channel, notch, false), "staging the FM notch failed");
	apply_rx_channel(channel);
}

void source_impl::set_agc(bool enabled, size_t port)
{
	std::lock_guard<std::mutex> cfg(config_mutex_);
	const uint32_t channel = ch(port);
	throw_on_fail(device_->set_rx_channel_agc(channel, enabled ? RFNM_AGC_DEFAULT : RFNM_AGC_OFF, false), "staging the AGC failed");
	apply_rx_channel(channel);
}

uint64_t source_impl::dropped_packets() const
{
	librfnm::health h = {};
	uint64_t dropped = 0;
	if(device_->get_health(&h) == RFNM_API_OK) {
		dropped = h.rx_pkts_dropped;
	}
	return dropped;
}

// The cmd message port accepts a PMT dict (or a single (key . value) pair) with the
// UHD-style keys freq, gain, antenna, bandwidth, rate and chan. chan selects the
// output port; without it (or with chan < 0) the command applies to every port.
void source_impl::handle_cmd(const pmt::pmt_t& msg)
{
	try {
		pmt::pmt_t dict;
		if(pmt::is_dict(msg)) {
			dict = msg;
		} else if(pmt::is_pair(msg)) {
			dict = pmt::dict_add(pmt::make_dict(), pmt::car(msg), pmt::cdr(msg));
		} else {
			d_logger->error("cmd message must be a PMT dict or a (key . value) pair");
			return;
		}

		std::vector<size_t> ports;
		const pmt::pmt_t chan = pmt::dict_ref(dict, KEY_CHAN, pmt::PMT_NIL);
		if(pmt::is_integer(chan) && pmt::to_long(chan) >= 0) {
			ports.push_back((size_t)pmt::to_long(chan));
		} else {
			for(size_t port = 0; port < channels_.size(); port++) {
				ports.push_back(port);
			}
		}

		// the rate first, deterministically: pmt dict ordering is unspecified, and the
		// per-channel keys below should configure against the new rate
		const pmt::pmt_t rate = pmt::dict_ref(dict, KEY_RATE, pmt::PMT_NIL);
		if(!pmt::eqv(rate, pmt::PMT_NIL)) {
			set_samp_rate(pmt::to_double(rate));
		}

		pmt::pmt_t keys = pmt::dict_keys(dict);
		for(size_t i = 0; i < pmt::length(keys); i++) {
			const pmt::pmt_t key = pmt::nth(i, keys);
			const pmt::pmt_t val = pmt::dict_ref(dict, key, pmt::PMT_NIL);
			const std::string name = pmt::symbol_to_string(key);
			if(name == "chan" || name == "rate") {
				continue;
			}
			if(name == "freq") {
				for(const size_t port : ports) {
					set_freq(pmt::to_double(val), port);
				}
			} else if(name == "gain") {
				for(const size_t port : ports) {
					set_gain(pmt::to_double(val), port);
				}
			} else if(name == "antenna") {
				for(const size_t port : ports) {
					set_antenna(pmt::symbol_to_string(val), port);
				}
			} else if(name == "bandwidth") {
				for(const size_t port : ports) {
					set_bandwidth(pmt::to_double(val), port);
				}
			} else {
				d_logger->warn("ignoring unknown cmd key '{}'", name);
			}
		}
	} catch(const std::exception& e) {
		d_logger->error("cmd failed: {}", e.what());
	}
}

} /* namespace rfnm */
} /* namespace gr */
