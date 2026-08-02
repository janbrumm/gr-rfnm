/*
 * Copyright 2026 RFNM.
 *
 * This file is part of gr-rfnm
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 */

/***********************************************************************************/
/* This file is hand-written (the block wraps a hardware driver; the auto          */
/* generator only sees the abstract interface). Keep it in sync with source.h.     */
/* BINDTOOL_GEN_AUTOMATIC(0)                                                       */
/* BINDTOOL_USE_PYGCCXML(0)                                                        */
/* BINDTOOL_HEADER_FILE(source.h)                                        */
/* BINDTOOL_HEADER_FILE_HASH(fd95ea25a0a6e2e680d4e1912b90fcb2)                     */
/***********************************************************************************/

#include <pybind11/complex.h>
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

namespace py = pybind11;

#include <gnuradio/rfnm/source.h>
// pydoc.h is automatically generated in the build directory
#include <source_pydoc.h>

void bind_source(py::module& m)
{

    using source = gr::rfnm::source;

    py::class_<source, gr::sync_block, gr::block, gr::basic_block, std::shared_ptr<source>>(m, "source", D(source))

        .def(py::init(&source::make),
             py::call_guard<py::gil_scoped_release>(),
             py::arg("dev"),
             py::arg("samp_rate"),
             py::arg("channels"),
             py::arg("freq"),
             py::arg("gain") = 0.0,
             py::arg("antenna") = "",
             py::arg("bandwidth") = 0.0,
             py::arg("dc_offset_auto") = true,
             D(source, make))

        .def_static("find",
                    &source::find,
                    py::call_guard<py::gil_scoped_release>(),
                    py::arg("dev") = "",
                    "List reachable RFNM devices; each line starts with a device string make() accepts. "
                    "Probing broadcasts on the network and claims USB interfaces - do not call while another process streams.")

        .def("set_samp_rate", &source::set_samp_rate, py::call_guard<py::gil_scoped_release>(), py::arg("rate"), "Set the device sample rate in Sps (stream restarts around a multi-second reclock)")
        .def("samp_rate", &source::samp_rate, py::call_guard<py::gil_scoped_release>())
        .def("set_freq", &source::set_freq, py::call_guard<py::gil_scoped_release>(), py::arg("freq"), py::arg("port") = 0, "Set the center frequency in Hz")
        .def("freq", &source::freq, py::arg("port") = 0)
        .def("set_gain", &source::set_gain, py::call_guard<py::gil_scoped_release>(), py::arg("gain"), py::arg("port") = 0, "Set the gain in dB (clamped device-side)")
        .def("gain", &source::gain, py::call_guard<py::gil_scoped_release>(), py::arg("port") = 0)
        .def("gain_min", &source::gain_min, py::call_guard<py::gil_scoped_release>(), py::arg("port") = 0)
        .def("gain_max", &source::gain_max, py::call_guard<py::gil_scoped_release>(), py::arg("port") = 0)
        .def("set_antenna", &source::set_antenna, py::call_guard<py::gil_scoped_release>(), py::arg("antenna"), py::arg("port") = 0, "Select the antenna (RF path) by name; \"\" = preferred path")
        .def("antenna", &source::antenna, py::call_guard<py::gil_scoped_release>(), py::arg("port") = 0)
        .def("antennas", &source::antennas, py::call_guard<py::gil_scoped_release>(), py::arg("port") = 0, "Antenna names available on the port's channel")
        .def("set_bandwidth", &source::set_bandwidth, py::call_guard<py::gil_scoped_release>(), py::arg("bandwidth"), py::arg("port") = 0, "Set the analog filter bandwidth in Hz; 0 = auto-track the sample rate")
        .def("bandwidth", &source::bandwidth, py::call_guard<py::gil_scoped_release>(), py::arg("port") = 0)
        .def("set_dc_offset_auto", &source::set_dc_offset_auto, py::call_guard<py::gil_scoped_release>(), py::arg("enabled"), py::arg("port") = 0)
        .def("set_bias_tee", &source::set_bias_tee, py::call_guard<py::gil_scoped_release>(), py::arg("enabled"), py::arg("port") = 0)
        .def("set_fm_notch", &source::set_fm_notch, py::call_guard<py::gil_scoped_release>(), py::arg("mode"), py::arg("port") = 0, "FM broadcast band notch: 'auto', 'on' or 'off'")
        .def("set_agc", &source::set_agc, py::call_guard<py::gil_scoped_release>(), py::arg("enabled"), py::arg("port") = 0)
        .def("dropped_packets", &source::dropped_packets, py::call_guard<py::gil_scoped_release>(), "Cumulative transport packets lost since the stream started")

        ;
}
