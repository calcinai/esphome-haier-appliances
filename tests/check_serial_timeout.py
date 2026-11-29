from time import monotonic
from ltchiptool.util.serialtool import SerialToolBase

class Input:
    timeout = 0
    in_waiting = 1
    def read(self, count):
        return b'\x15' * count

reader = SerialToolBase.__new__(SerialToolBase)
reader.s = Input()
reader.read_timeout = 0.01
started = monotonic()
reply = reader.read()
assert monotonic() - started < 0.2
assert reply and set(reply) == {0x15}
assert reader.read(count=4) == b'\x15' * 4
reader.s.in_waiting = 0
try:
    reader.read()
except TimeoutError:
    pass
else:
    raise AssertionError('Expected an empty-read timeout')
print('PASS: continuous input returns; fixed-size reads and empty timeouts preserved.')
