#!/usr/bin/env python3

# ****************************************************************************
# Copyright 2019 The Apollo Authors. All Rights Reserved.
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
#  You may obtain a copy of the License at
#
# http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
# ****************************************************************************
# -*- coding: utf-8 -*-
"""Module for example of record trans."""

import sys

from pycyber import cyber, record


def test_record_trans(reader_path, writer_path):
    """
    Record trans.
    """
    fwriter = record.RecordWriter()
    if not fwriter.open(writer_path):
        print("Failed to open record writer!")
        return False
    print("+++ Begin to trans +++")

    fread = record.RecordReader(reader_path)
    seen_channels = set()
    count = 0
    for channelname, msg, datatype, timestamp in fread.read_messages():
        if channelname not in seen_channels:
            desc = fread.get_protodesc(channelname)
            fwriter.write_channel(channelname, datatype, desc)
            seen_channels.add(channelname)
        fwriter.write_message(channelname, msg, timestamp)
        count += 1
    fwriter.close()
    print("-" * 80)
    print("Message count: %d" % count)
    print("Channel info: ")
    channel_list = fread.get_channellist()
    print("Channel count: %d" % len(channel_list))
    print(channel_list)
    return True


if __name__ == "__main__":
    if len(sys.argv) < 3:
        print("Usage: %s <input.record> <output.record>" % sys.argv[0])
        sys.exit(1)

    cyber.init()
    ok = test_record_trans(sys.argv[1], sys.argv[2])
    cyber.shutdown()
    sys.exit(0 if ok else 1)
