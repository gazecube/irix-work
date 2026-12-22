"""Check generated lowering against an actual native C struct, not a swap oracle."""
from pathlib import Path
import random
import subprocess
import sys
import tempfile
import unittest

TOOLS = Path(__file__).resolve().parents[1] / 'tools'
sys.path.insert(0, str(TOOLS))
from nm_bitfields import Field, Layout, XM_STRING_OPT


class BitfieldTest(unittest.TestCase):
    def test_invalid_layouts(self):
        for fields in ((Field('x', 2, 31, 0),),
                       (Field('x', 2, 0, 0), Field('y', 1, 1, 4)),
                       (Field('x', 2, 0, 0), Field('y', 1, 4, 1))):
            with self.assertRaises(ValueError):
                Layout('invalid', 32, fields)

    def test_round_trip(self):
        rng = random.Random(123)
        for value in [0, 0xffffffff] + [1 << i for i in range(32)] + [rng.getrandbits(32) for _ in range(1000)]:
            self.assertEqual(value, XM_STRING_OPT.convert(XM_STRING_OPT.convert(value, True), False))

    def test_native_struct_and_mixed_width(self):
        encode = XM_STRING_OPT.expression('v', True)
        decode = XM_STRING_OPT.expression('v', False)
        source = r'''
#include <stdint.h>
#include <string.h>
#include <stddef.h>
#include <assert.h>
typedef struct {
 unsigned optimized:1, width_updated:1, direction:2, charset_index:4, char_count:8;
 uint16_t pixel_width;
 char text[2];
} Opt;
static uint32_t encode(uint32_t v) { return ENCODE; }
static uint32_t decode(uint32_t v) { return DECODE; }
int main(void) {
 Opt o; uint32_t native, source; unsigned direction, charset, count;
 assert(offsetof(Opt,pixel_width)==2); assert(offsetof(Opt,text)==4);
 for(direction=0;direction<4;direction++)
 for(charset=0;charset<16;charset++)
 for(count=0;count<256;count++) {
  source=0xc0000000u | direction<<28 | charset<<24 | count<<16 | 54321u;
  native=encode(source); memset(&o,0,sizeof(o));memcpy(&o,&native,4);
  assert(o.optimized==1 && o.width_updated==1 && o.direction==direction);
  assert(o.charset_index==charset && o.char_count==count && o.pixel_width==54321);
  memcpy(o.text,"Hi",2);
  /* The exact operation that currently destroys the translated header. */
  o.pixel_width=0;
  memcpy(&native,&o,4);
  assert(decode(native)==(source & 0xffff0000u));
  assert(o.text[0]=='H' && o.text[1]=='i');
 }
 return 0;
}
'''.replace('ENCODE', encode).replace('DECODE', decode)
        with tempfile.TemporaryDirectory(prefix='nm-bitfields-') as tmp:
            path = Path(tmp)
            (path/'check.c').write_text(source)
            subprocess.run(['cc', '-m32', '-O2', '-Wall', '-Werror', str(path/'check.c'), '-o', str(path/'check')], check=True)
            subprocess.run([str(path/'check')], check=True)


if __name__ == '__main__':
    unittest.main()
