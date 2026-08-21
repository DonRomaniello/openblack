#!/usr/bin/env python3

import sys
import os


def write_u32(f, value):
    f.write(value.to_bytes(4, byteorder='little'))


def write_string(f, value):
    f.write(value.encode('ascii') + b'\0')


def write_instruction(f, code, mode, data_type, data, line):
    """Write one 20-byte VMInstruction (see components/ScriptLibrary)."""
    write_u32(f, code)
    write_u32(f, mode)
    write_u32(f, data_type)
    write_u32(f, data)
    write_u32(f, line)


def main(file_name):
    version_black_and_white = 7
    version_creature_isle = 8
    version_black_and_white_2 = 12

    # Opcodes (see components/ScriptLibrary/include/LHVMTypes.h)
    opcode_jmp = 20
    opcode_line = 30
    # VMMode jump directions
    mode_backward = 0
    # Data types
    data_type_none = 0
    data_type_int = 1

    with open(file_name, "wb") as f:
        # Magic number
        f.write(b"LHVM")
        # Version of the file
        write_u32(f, version_black_and_white)
        # Number of variables
        write_u32(f, 0)
        # Number of instructions
        write_u32(f, 2)
        # A minimal LandControlAll body: no-op, then yield until the next game
        # turn by jumping back, forever. This mirrors how the real land control
        # scripts idle, so mock runs exercise the VM scheduler every turn.
        write_instruction(f, opcode_line, 0, data_type_none, 0, 1)
        write_instruction(f, opcode_jmp, mode_backward, data_type_int, 0, 2)
        # Number of Auto (autostarted) scripts; the game starts LandControlAll
        # by name, so none are needed here
        write_u32(f, 0)
        # Number of Scripts
        write_u32(f, 1)
        # Script record: name, filename, type, variables offset, variables,
        # instruction address, parameter count, script id
        write_string(f, "LandControlAll")
        write_string(f, "challenge.txt")
        write_u32(f, 1)  # ScriptType::Script
        write_u32(f, 0)  # variables offset
        write_u32(f, 0)  # number of local variables
        write_u32(f, 0)  # instruction address
        write_u32(f, 0)  # parameter count
        write_u32(f, 1)  # script id
        # Number of Data segments
        write_u32(f, 0)


if __name__ == '__main__':
    import argparse
    parser = argparse.ArgumentParser(description='Generate minimal Challenge Files.')
    parser.add_argument('--output-file', required=True, help='Where to generate challenge.')
    args = parser.parse_args()
    main(args.output_file)
