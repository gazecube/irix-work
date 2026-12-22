import copy
import hashlib
import io
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

BASE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(BASE/'tools'))
sys.path.insert(0, str(BASE.parents[1]/'irix-re'/'recomp'/'tools'))
import nm_swap
import link_stack_n32 as L


class DataTypeTest(unittest.TestCase):
    def setUp(self):
        self.text = b'#override\n<Key>Return:Return()\x00'
        self.obj = SimpleNamespace(
            name='Manager.o', syms=[], data=b'',
            sec=[{'no':0,'name':'.data','type':L.SHT_PROGBITS,'flags':3}],
            image={0:bytearray(b'\x12\x34\x56\x78'+self.text+b'\x00\x00\x00')})
        self.decl = dict(member='Manager.o', section='.data', offset=4,
                         size=len(self.text), type='char[]',
                         sha256=hashlib.sha256(self.text).hexdigest())

    def apply(self, declarations):
        with tempfile.NamedTemporaryFile() as corpus:
            with patch.object(nm_swap, 'Dwarf', return_value=SimpleNamespace(vars=[])), \
                 patch.object(L, 'Obj', return_value=SimpleNamespace(syms=[])):
                nm_swap.apply(SimpleNamespace(objs=[self.obj]), corpus.name,
                              log=io.StringIO(), byte_arrays=declarations)

    def test_preserves_writable_byte_array_and_converts_neighbor(self):
        self.apply([self.decl])
        self.assertEqual(self.obj.image[0][:4], b'\x78\x56\x34\x12')
        self.assertEqual(self.obj.image[0][4:4+len(self.text)], self.text)

    def test_baseline_reproduces_writable_string_corruption(self):
        self.apply([])
        self.assertNotEqual(self.obj.image[0][4:4+len(self.text)], self.text)

    def test_rejects_wrong_binary_or_range(self):
        for update in (dict(sha256='0'*64), dict(offset=-1), dict(size=999),
                       dict(section='.missing'), dict(type='int[]'),
                       dict(member='Other.o')):
            with self.subTest(update=update), self.assertRaises(ValueError):
                self.apply([self.decl | update])


if __name__ == '__main__':
    unittest.main()
