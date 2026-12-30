#!/usr/bin/python3
# SPDX-License-Identifier: MIT
from __future__ import annotations
import argparse
import xml.etree.ElementTree as ET
from pathlib import Path

p=argparse.ArgumentParser(allow_abbrev=False)
p.add_argument('--locale',required=True);p.add_argument('--base',required=True);p.add_argument('--output',required=True)
a=p.parse_args();tree=ET.parse(a.base);root=tree.getroot();root.set('language',a.locale)
for message in root.findall('.//message'):
 source=message.find('source');translation=message.find('translation')
 if source is not None and translation is not None:
  translation.attrib.pop('type',None);translation.text=source.text or ''
Path(a.output).parent.mkdir(parents=True,exist_ok=True)
tree.write(a.output,encoding='utf-8',xml_declaration=True)
