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
            assert item['id'] not in lessons, f"Duplicate lesson ID in {f}"
            lessons[item['id']]=dict(title=item['title'],hint=item.get('intro',''),steps=item['steps'],check=item.get('check',''))
directory=json.loads((base/'directory.json').read_text(encoding='utf-8-sig'))
listed=[key for topic in directory['topics'] for key in topic['ids']]
assert set(listed)==set(lessons) and len(listed)==len(lessons), 'List each lesson once in directory.json'
for name,ids,key in directory['routes']:
    assert ids and set(ids)<=set(lessons) and len(set(ids))==len(ids), name
ui=Path('Build/ShowPlanner')
tools=(ui/'desk.html').read_text(encoding='utf8')
keys=[k for part in re.findall(r'<button data-tabs="([^"]+)">',tools) for k in part.split()]
assert all(k in lessons for k in keys),set(keys)-set(lessons)
text='// Built by Build/Pack-Guide65.py from the illustrated tutorial.\nwindow.TSAVGuide65='+json.dumps(lessons,ensure_ascii=False,separators=(',',':'))+';\n'
text+='window.TSAVLibrary66='+json.dumps(directory,ensure_ascii=False,separators=(',',':'))+';\n'
(ui/'guide65.js').write_bytes(text.encode('utf8'))
print(len(lessons),'guided lessons,',len(keys),'Operations tools')
