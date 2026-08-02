#!/usr/bin/env python
# -*- coding: utf-8 -*-
#
# Copyright 2026 RFNM.
#
# SPDX-License-Identifier: GPL-3.0-or-later
#

# Hardware-free QA. These tests deliberately touch ONLY the local transport (a
# /dev/rfnm_* device-node probe): USB and network discovery claim interfaces that
# other processes - possibly streaming from a board on the same bench - may be using.

from gnuradio import gr, gr_unittest
try:
    from gnuradio.rfnm import source
except ImportError:
    import os
    import sys
    dirname, filename = os.path.split(os.path.abspath(__file__))
    sys.path.append(os.path.join(dirname, "bindings"))
    from gnuradio.rfnm import source


class qa_source(gr_unittest.TestCase):

    def test_001_find_local(self):
        # runs the full discovery path; [] off the device, one entry on an RFNM itself
        devices = source.find('local')
        self.assertIsInstance(devices, list)

    def test_002_bad_device_string(self):
        # parse error, raised before any transport is touched
        with self.assertRaises(ValueError):
            source.find('gibberish:x')

    def test_003_channel_validation_before_device_open(self):
        # both raise in channel-list normalization, before any transport is touched
        with self.assertRaises(ValueError):
            source('local', 2e6, [], 100e6)
        with self.assertRaises(ValueError):
            source('local', 2e6, [8], 100e6)

    def test_004_bad_samp_rate(self):
        # raises before any transport is touched
        with self.assertRaises(ValueError):
            source('local', 0, [0], 100e6)
        with self.assertRaises(ValueError):
            source('local', -2.4e6, [0], 100e6)

    def test_005_no_device_raises_cleanly(self):
        if source.find('local'):
            self.skipTest('a local RFNM device is present')
        with self.assertRaises((RuntimeError, ValueError)):
            source('local', 2e6, [0], 100e6)


if __name__ == '__main__':
    gr_unittest.run(qa_source)
