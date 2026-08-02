/* -*- c++ -*- */
/*
 * Copyright 2026 RFNM.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef INCLUDED_RFNM_SOURCE_IMPL_H
#define INCLUDED_RFNM_SOURCE_IMPL_H

#include <gnuradio/rfnm/source.h>

#include <librfnm/device.h>
#include <librfnm/rx_stream.h>

#include <array>
#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>

namespace gr {
namespace rfnm {

// librfnm lives in the top-level namespace ::rfnm, which this block's gr::rfnm
// namespace shadows; every librfnm reference goes through this alias.
namespace librfnm = ::rfnm;

class source_impl : public source
{
public:
	source_impl(const std::string& dev,
		double samp_rate,
		const std::vector<size_t>& channels,
		double freq,
		double gain,
		const std::string& antenna,
		double bandwidth,
		bool dc_offset_auto);
	~source_impl() override;

	bool start() override;
	bool stop() override;

	int work(int noutput_items, gr_vector_const_void_star& input_items, gr_vector_void_star& output_items) override;

	void set_samp_rate(double rate) override;
	double samp_rate() const override;
	void set_freq(double freq, size_t port) override;
	double freq(size_t port) const override;
	void set_gain(double gain, size_t port) override;
	double gain(size_t port) const override;
	double gain_min(size_t port) const override;
	double gain_max(size_t port) const override;
	void set_antenna(const std::string& antenna, size_t port) override;
	std::string antenna(size_t port) const override;
	std::vector<std::string> antennas(size_t port) const override;
	void set_bandwidth(double bandwidth, size_t port) override;
	double bandwidth(size_t port) const override;
	void set_dc_offset_auto(bool enabled, size_t port) override;
	void set_bias_tee(bool enabled, size_t port) override;
	void set_fm_notch(const std::string& mode, size_t port) override;
	void set_agc(bool enabled, size_t port) override;
	uint64_t dropped_packets() const override;

private:
	uint32_t ch(size_t port) const;
	enum rfnm_rf_path resolve_path(uint32_t channel, const std::string& antenna) const;
	int16_t auto_bw_mhz() const;
	static int16_t user_bw_mhz(double bandwidth);
	void warn_transport_budget() const;
	// Commits the staged configuration of one channel. The apply mask holds only this
	// channel: the device validates every channel named in a mask, and the unconfigured
	// defaults of channels this block does not own would fail a wider mask.
	void apply_rx_channel(uint32_t channel);
	void retighten_auto_bw();
	void start_stream_locked();
	void stop_stream_locked();
	void handle_cmd(const pmt::pmt_t& msg);

	std::unique_ptr<librfnm::device> device_;
	std::unique_ptr<librfnm::rx_stream> stream_;
	std::vector<uint32_t> channels_; // ascending device channel ids; index = output port
	uint8_t ch_mask_ = 0;
	uint64_t samp_rate_ = 0;
	std::vector<bool> bw_auto_; // per port: analog filter tracks the sample rate
	std::vector<bool> dc_auto_; // per port: librfnm automatic DC offset removal

	// config_mutex_ serializes configuration paths (setters, cmd port, stream restart)
	// against each other; stream_mutex_ guards the stream_ pointer between work() and
	// the set_samp_rate() stream restart. Configuring against a live stream is safe
	// (librfnm serializes control transactions internally), so work() never takes
	// config_mutex_.
	mutable std::mutex config_mutex_;
	std::mutex stream_mutex_;

	std::atomic<bool> tags_pending_{ false };
	// per-port tuned frequency echoed back by the device; lock-free so work() can tag
	// samples without contending with a setter holding config_mutex_ through an apply
	std::array<std::atomic<int64_t>, librfnm::MAX_RX_CHANNELS> freq_cache_{};
	uint64_t last_dropped_ = 0;
	std::chrono::steady_clock::time_point last_drop_log_{};
	std::chrono::steady_clock::time_point last_drop_check_{};
};

} // namespace rfnm
} // namespace gr

#endif /* INCLUDED_RFNM_SOURCE_IMPL_H */
