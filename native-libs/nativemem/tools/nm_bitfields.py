#!/usr/bin/env python3
"""Generate scalar expressions for typed bitfield lowering.

Memory stays in the native C layout. Only the value consumed/produced by a
translated bitfield instruction sequence is rearranged. This is not an endian
memory accessor: a caller must prove the access type before using the result.
Offsets below count from the least significant bit of each scalar value.
"""
from dataclasses import dataclass


@dataclass(frozen=True)
class Field:
    name: str
    width: int
    source_bit: int
    native_bit: int


@dataclass(frozen=True)
class Layout:
    name: str
    bits: int
    fields: tuple

    def __post_init__(self):
        if self.bits not in (8, 16, 32):
            raise ValueError('Only scalar layouts up to 32 bits are supported')
        for attr in ('source_bit', 'native_bit'):
            used = 0
            for field in self.fields:
                bit = getattr(field, attr)
                if field.width < 1 or bit < 0 or bit + field.width > self.bits:
                    raise ValueError(f'{field.name}: invalid {attr} range')
                mask = ((1 << field.width) - 1) << bit
                if used & mask:
                    raise ValueError(f'{field.name}: overlapping {attr} range')
                used |= mask

    def convert(self, value, to_native):
        result = 0
        for field in self.fields:
            src, dst = field.source_bit, field.native_bit
            if not to_native:
                src, dst = dst, src
            result |= ((value >> src) & ((1 << field.width) - 1)) << dst
        return result

    def expression(self, variable, to_native):
        """Caller passes a temporary so the source expression is evaluated once."""
        parts = []
        for field in self.fields:
            src, dst = field.source_bit, field.native_bit
            if not to_native:
                src, dst = dst, src
            parts.append(f'((({variable} >> {src}) & 0x{(1 << field.width)-1:x}u) << {dst})')
        return '(' + ' | '.join(parts) + ')'


# XmI.h, Motif 1.2 _XmStringOptRec. This describes the optimized header
# only; the nonoptimized _XmStringRec union arm needs its own layout.
XM_STRING_OPT = Layout('_XmStringOptRec header', 32, (
    Field('optimized', 1, 31, 0),
    Field('width_updated', 1, 30, 1),
    Field('direction', 2, 28, 2),
    Field('charset_index', 4, 24, 4),
    Field('char_count', 8, 16, 8),
    Field('pixel_width', 16, 0, 16),
))
