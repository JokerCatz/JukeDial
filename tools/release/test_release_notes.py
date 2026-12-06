#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Unit tests of the release notes and the linked-vs-attached assets of tools/release.py (short notes per host, unchanged card pack /
web tool zip linked to the previous release instead of attached, SHA256SUMS of the attached files only).
Run: python3 tools/release/test_release_notes.py   (standard library only; no build, no esptool, no network)."""
import contextlib, io, json, os, shutil, sys, tempfile, unittest, zipfile
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import release as R

V, P = '2026.02.02', '2026.01.01'
NOTES = {'zh-TW': ['甲', '乙', '丙'], 'zh-CN': ['甲', '乙', '丙'], 'en': ['a', 'b', 'c']}

def mkzip(files):
    b = io.BytesIO()
    with zipfile.ZipFile(b, 'w') as z:
        for n, d in files.items(): z.writestr(n, d)
    return b.getvalue()

def card(version, extra=b''): return mkzip({'README.txt': b'x' + extra, '_player/pack.txt': f'pack=1\nversion={version}\n'.encode()})
def web(page=b'p'): return mkzip({'index.html': page, 'serve.sh': b's', 'README.txt': R.README.encode()})

class T(unittest.TestCase):
    def setUp(self):
        self.t = tempfile.mkdtemp(prefix='relnotes'); self.out = os.path.join(self.t, V); os.makedirs(self.out)
        self.prev = os.path.join(self.t, P); os.makedirs(self.prev)
        open(os.path.join(self.prev, f'jukedial-{P}-card.zip'), 'wb').write(card(P))
        open(os.path.join(self.prev, f'jukedial-{P}-webtool.zip'), 'wb').write(web())
    def tearDown(self): shutil.rmtree(self.t, ignore_errors=True)

    def release(self, blobs, prev=True, version=V, out=None):
        with contextlib.redirect_stdout(io.StringIO()):
            names, where = R.attach_zips(out or self.out, version, blobs, self.prev if prev else None, P if prev else None)
            R.write_notes_and_sums(out or self.out, version, NOTES, where, names)
        return names, where

    def notes(self, host, d=None): return open(os.path.join(d or self.out, f'RELEASE_NOTES.{host}.md'), encoding='utf-8').read()

    def test_unchanged_card_is_linked_not_attached(self):
        names, where = self.release({'card': card(V), 'webtool': web()})   # only the version= line differs
        self.assertEqual(where, {'card': P, 'webtool': P}); self.assertEqual(names, [])
        self.assertFalse(os.path.exists(os.path.join(self.out, f'jukedial-{V}-card.zip')))
        self.assertIn(f'[jukedial-{P}-card.zip](https://github.com/JokerCatz/JukeDial/releases/download/{P}/jukedial-{P}-card.zip)', self.notes('github'))
        self.assertIn('unchanged', self.notes('github')); self.assertNotIn(f'`jukedial-{V}-card.zip`', self.notes('github'))
        self.assertEqual(json.load(open(os.path.join(self.out, 'LINKED.json'))), {'card': P, 'webtool': P})

    def test_changed_card_content_is_attached(self):
        names, where = self.release({'card': card(V, b'new'), 'webtool': web()})
        self.assertEqual(where['card'], V); self.assertIn(f'jukedial-{V}-card.zip', names)
        self.assertIn(f'`jukedial-{V}-card.zip`', self.notes('gitee'))

    def test_changed_webtool_is_attached(self):
        names, where = self.release({'card': card(V), 'webtool': web(b'changed')})
        self.assertEqual(where, {'card': P, 'webtool': V}); self.assertEqual(names, [f'jukedial-{V}-webtool.zip'])
        self.assertTrue(os.path.isfile(os.path.join(self.out, f'jukedial-{V}-webtool.zip')))
        self.assertIn(f'offline: `jukedial-{V}-webtool.zip`', self.notes('github'))

    def test_hosts_link_their_own_host(self):
        self.release({'card': card(V), 'webtool': web()})
        gh, ge = self.notes('github'), self.notes('gitee')
        self.assertIn(R.WEB_URL, gh); self.assertNotIn('github.io', ge)   # GitHub Pages only on the GitHub notes
        self.assertNotIn('gitee.com', gh); self.assertNotIn('github.com', ge)
        self.assertIn(f'https://gitee.com/jokercatz/JukeDial/releases/download/{P}/jukedial-{P}-webtool.zip', ge)
        self.assertIn(f'https://gitee.com/jokercatz/JukeDial/blob/{V}/CHANGELOG.md', ge)
        self.assertIn(f'https://github.com/JokerCatz/JukeDial/blob/{V}/CHANGELOG.md', gh)

    def test_no_previous_attaches_everything(self):
        names, where = self.release({'card': card(V), 'webtool': web()}, prev=False)
        self.assertEqual(sorted(names), [f'jukedial-{V}-card.zip', f'jukedial-{V}-webtool.zip']); self.assertEqual(where, {'card': V, 'webtool': V})
        self.assertFalse(os.path.exists(os.path.join(self.out, 'LINKED.json')))

    def test_sha256sums_lists_only_attached(self):
        open(os.path.join(self.out, f'jukedial-{V}-round.bin'), 'wb').write(b'r')
        with contextlib.redirect_stdout(io.StringIO()):
            names, where = R.attach_zips(self.out, V, {'card': card(V), 'webtool': web(b'changed')}, self.prev, P)
            R.write_notes_and_sums(self.out, V, NOTES, where, [f'jukedial-{V}-round.bin'] + names)
        listed = [ln.split('  ')[1] for ln in open(os.path.join(self.out, 'SHA256SUMS')).read().splitlines()]
        self.assertEqual(listed, [f'jukedial-{V}-round.bin', f'jukedial-{V}-webtool.zip'])

    def test_chain_follows_linked_json(self):
        """the previous release linked its card too: the next one compares with (and links) the release that holds the file"""
        self.release({'card': card(V), 'webtool': web(b'changed')})
        v3 = '2026.03.03'; out3 = os.path.join(self.t, v3); os.makedirs(out3)
        with contextlib.redirect_stdout(io.StringIO()): names, where = R.attach_zips(out3, v3, {'card': card(v3), 'webtool': web(b'changed')}, self.out, V)
        self.assertEqual(where, {'card': P, 'webtool': V}); self.assertEqual(names, [])

    def test_bullets_list_and_string(self):
        p = os.path.join(self.t, 'n.json')
        json.dump({'zh-TW': ['一', '二'], 'zh-CN': '单', 'en': ['x', 'y', 'z']}, open(p, 'w', encoding='utf-8'), ensure_ascii=False)
        n = R.load_notes(p); self.assertEqual(n['zh-CN'], ['单']); self.assertEqual(n['en'], ['x', 'y', 'z'])
        md = R.render_notes(V, 'github', n, {'card': V, 'webtool': V})
        self.assertIn('**繁中**\n- 一\n- 二\n\n**简中**\n- 单\n\n**English**\n- x\n- y\n- z\n\n## Downloads\n', md)
        self.assertEqual(md.count('CHANGELOG.md'), 2)   # one closing line: [CHANGELOG.md](.../CHANGELOG.md)
        for bad in ({'zh-TW': [], 'zh-CN': 'a', 'en': 'b'}, {'zh-TW': ['a', ''], 'zh-CN': 'a', 'en': 'b'}, {'zh-TW': 'a', 'en': 'b'}):
            json.dump(bad, open(p, 'w'))
            with self.assertRaises(SystemExit), contextlib.redirect_stderr(io.StringIO()): R.load_notes(p)

if __name__ == '__main__':
    unittest.main(verbosity=1)
