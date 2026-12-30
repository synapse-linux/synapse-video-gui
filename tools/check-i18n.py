#!/usr/bin/python3
# SPDX-License-Identifier: MIT
from __future__ import annotations
import json,xml.etree.ElementTree as ET
from pathlib import Path
root=Path(__file__).resolve().parent.parent
manifest=json.load(open(root/'localization/LOCALIZATION-LOCALES.json'))
expected=[x['synapseId'] for x in manifest['locales']]
actual=(root/'gui/i18n/locales.txt').read_text().splitlines()
assert len(actual)==64==len(set(actual));assert actual==expected
catalog=ET.parse(root/'gui/i18n/synapse-video-gui_en_US.ts').getroot();assert catalog.get('language')=='en_US'
messages=catalog.findall('.//message');assert len(messages)>=20
for message in messages:
 source=message.findtext('source');translation=message.find('translation');assert source and translation is not None and translation.get('type')!='unfinished' and translation.text==source
print(f'RESULT=PASS locales={len(actual)} en_US_messages={len(messages)} fallback_catalogs=development-only')
