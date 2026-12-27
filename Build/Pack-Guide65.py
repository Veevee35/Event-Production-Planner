from pathlib import Path
import re,json
base=Path('Docs/Tutorial')
lessons={}
for f in sorted(base.glob('*.json')):
    source=json.loads(f.read_text(encoding='utf-8-sig'))
    if isinstance(source,list):
        for item in source:
            if not isinstance(item,dict) or not item.get('id') or not item.get('steps'):
                continue
            lessons[item['id']]=dict(title=item['title'],hint=item.get('intro',''),steps=item['steps'],check=item.get('check',''))
ui=Path('Build/ShowPlanner')
tools=(ui/'desk.html').read_text(encoding='utf8')
keys=[k for part in re.findall(r'<button data-tabs="([^"]+)">',tools) for k in part.split()]
assert all(k in lessons for k in keys),set(keys)-set(lessons)
text='// Built by Build/Pack-Guide65.py from the illustrated tutorial.\nwindow.TSAVGuide65='+json.dumps(lessons,ensure_ascii=False,separators=(',',':'))+';\n'
(ui/'guide65.js').write_bytes(text.encode('utf8'))
print(len(lessons),'guided lessons,',len(keys),'Operations tools')
