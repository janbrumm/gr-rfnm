/* -*- c++ -*- */
/*
 * Copyright 2026 RFNM.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef INCLUDED_RFNM_SOURCE_H
#define INCLUDED_RFNM_SOURCE_H

#include <gnuradio/rfnm/api.h>
#include <gnuradio/sync_block.h>
#include <cstdint>
#include <string>
#include <vector>

namespace gr {
namespace rfnm {

/*!
 * \brief RX source for RFNM devices via librfnm (>= 0.2.0).
 * \ingroup rfnm
 *
 * Streams complex float samples from one or more RX channels of an RFNM
 * device. One output port per requested channel, in ascending channel order.
 *
 * Device selection string:
 *   ""            first device found on any transport
 *   "local"       the on-device zero-copy transport (running on the RFNM itself)
 *   "usb"         first USB device
 *   "usb:SERIAL"  USB device with that serial number
 *   "eth:IP"      network device at that IPv4 address ("tcp:IP" also accepted)
 *   "SERIAL"      bare string, treated as a USB serial number
 *
 * Runtime control is available through the setters below and through the
 * "cmd" message port, which accepts a PMT dict (or a single (key . value)
 * pair) with the UHD-style keys "freq", "gain", "antenna", "bandwidth",
 * "rate" and "chan". "chan" selects the output port the command applies to;
 * without it the command applies to every port ("rate" is device-wide).
 *
 * On stream start, after every configuration change and after a transport
 * overflow, the block emits "rx_time", "rx_rate" and "rx_freq" tags. The
 * rx_time value is the librfnm stream timestamp (nanoseconds since stream
 * start), formatted as the usual (uint64 seconds . double fraction) pair.
 *
 * A sample-rate change reclocks the device's baseband processor, which can
 * take several seconds and restarts the stream; expect a gap. All other
 * setters keep the stream running.
 */
class RFNM_API source : virtual public gr::sync_block
{
public:
    typedef std::shared_ptr<source> sptr;

    /*!
     * \brief Open an RFNM device and create a source block for it.
     *
     * \param dev device selection string, see the class description
     * \param samp_rate sample rate in Sps, synthesized in 1 kHz steps within the device-reported range (validated device-side)
     * \param channels RX channel numbers to stream; one output port per channel, ports follow ascending channel order
     * \param freq initial center frequency in Hz, applied to all requested channels
     * \param gain initial gain in dB, applied to all requested channels (clamped device-side to the channel's range)
     * \param antenna initial antenna (RF path) name for all requested channels; "" selects each channel's preferred path
     * \param bandwidth analog filter bandwidth in Hz; 0 = automatic, tracks the sample rate with the driver-suggested bandwidth
     * \param dc_offset_auto enable librfnm's ADC-interleaving-aware automatic DC offset removal
     */
    static sptr make(const std::string& dev,
                     double samp_rate,
                     const std::vector<size_t>& channels,
                     double freq,
                     double gain = 0.0,
                     const std::string& antenna = "",
                     double bandwidth = 0.0,
                     bool dc_offset_auto = true);

    /*!
     * \brief List reachable RFNM devices without opening them.
     *
     * \param dev transport filter: "" probes all transports, or one of
     *            "local", "usb", "eth". Note that probing broadcasts on the
     *            network and claims USB interfaces for the duration of the
     *            probe - do not call it while another process is streaming.
     * \return one human-readable line per device, each starting with the
     *         device string ("usb:SERIAL", "eth:IP", "local") that make()
     *         accepts as \p dev.
     */
    static std::vector<std::string> find(const std::string& dev = "");

    //! Set the device sample rate in Sps. Stops and restarts the stream around a multi-second baseband reclock.
    virtual void set_samp_rate(double rate) = 0;
    virtual double samp_rate() const = 0;

    //! Set the center frequency in Hz of the channel behind an output port.
    virtual void set_freq(double freq, size_t port = 0) = 0;
    virtual double freq(size_t port = 0) const = 0;

    //! Set the gain in dB (clamped device-side; a warning is logged when the device clamps).
    virtual void set_gain(double gain, size_t port = 0) = 0;
    virtual double gain(size_t port = 0) const = 0;
    virtual double gain_min(size_t port = 0) const = 0;
    virtual double gain_max(size_t port = 0) const = 0;

    //! Select the antenna (RF path) by name; "" selects the channel's preferred path.
    virtual void set_antenna(const std::string& antenna, size_t port = 0) = 0;
    virtual std::string antenna(size_t port = 0) const = 0;
    //! Names of the antennas available on the channel behind an output port.
    virtual std::vector<std::string> antennas(size_t port = 0) const = 0;

    //! Set the analog filter bandwidth in Hz; 0 = automatic (tracks the sample rate).
    virtual void set_bandwidth(double bandwidth, size_t port = 0) = 0;
    virtual double bandwidth(size_t port = 0) const = 0;

    virtual void set_dc_offset_auto(bool enabled, size_t port = 0) = 0;
    virtual void set_bias_tee(bool enabled, size_t port = 0) = 0;
    //! FM broadcast band notch filter: "auto", "on" or "off".
    virtual void set_fm_notch(const std::string& mode, size_t port = 0) = 0;
    virtual void set_agc(bool enabled, size_t port = 0) = 0;

    //! Cumulative transport packets lost since the stream started. A rising count means the transport cannot sustain the rate.
    virtual uint64_t dropped_packets() const = 0;
};

} // namespace rfnm
} // namespace gr

#endif /* INCLUDED_RFNM_SOURCE_H */
