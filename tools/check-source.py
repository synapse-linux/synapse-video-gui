#!/usr/bin/python3
# SPDX-License-Identifier: MIT
import re
from pathlib import Path
root=Path(__file__).resolve().parent.parent
text='\n'.join(p.read_text() for p in (root/'gui').glob('*.cpp'))
for pattern in (r'\bstd::system\s*\(', r'(?<!:)\bsystem\s*\(', r'\bpopen\s*\(', r'shell\s*=\s*true', r'\bffmpeg\b', r'\bffprobe\b'):
 assert re.search(pattern,text,re.IGNORECASE) is None,pattern
assert 'QProcess' in (root/'gui/contract_client.h').read_text()
print('RESULT=PASS shell_invocations=0 media_engine_invocations=0')
