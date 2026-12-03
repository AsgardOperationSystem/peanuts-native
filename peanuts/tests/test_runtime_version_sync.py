"""The app's companion runtime number (Installer.RUNTIME_VERSION) must equal the one the C++ runtime reports (DualScreenRuntimeVersion): a package's
min_runtime is checked against both, so a bump of one alone lets the app install a package the runtime then refuses (or the reverse). Also source checks for
the game list's atomic updates and the download cap."""
import re
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
JAVA = REPO / 'android/app/src/main/java/dev'


def read(p):
    return Path(p).read_text(encoding='utf-8')


class RuntimeVersionSync(unittest.TestCase):
    def test_same_number(self):
        h = re.search(r'DualScreenRuntimeVersion\s*=\s*(\d+)', read(REPO / 'dm/peanuts/rt/mods/mod_runtime.h'))
        j = re.search(r'RUNTIME_VERSION\s*=\s*(\d+)', read(JAVA / 'peanuts/Installer.java'))
        self.assertTrue(h and j)
        self.assertEqual(h.group(1), j.group(1), 'bump mod_runtime.h and Installer.RUNTIME_VERSION together')


class GameListSource(unittest.TestCase):
    def test_read_modify_write_is_locked(self):
        self.assertRegex(read(JAVA / 'nxnative/android/Folders.java'), r'synchronized \(Game\.class\) \{[^}]*Game\.load\(a\)(?s:.*?)Game\.save\(a, list\)')
        m = read(JAVA / 'nxnative/android/MainActivity.java')
        removes = [i.start() for i in re.finditer(r'list\.removeIf\(x -> x\.gameDir\.equals\(g\.gameDir\)\)', m)]
        self.assertGreaterEqual(len(removes), 2)   # Remove and Remove-copy
        for at in removes: self.assertIn('synchronized (Game.class) {', m[max(0, at - 120):at], 'a Remove that loads and saves the list must hold the Game lock')

    def test_damaged_entry_is_skipped_and_kept(self):
        g = read(JAVA / 'nxnative/android/Game.java')
        self.assertIn('"list.bad"', g)
        self.assertRegex(g, r'try \{ out\.add\(fromJson\(a\.getJSONObject\(i\)\)\); \} catch \(JSONException')

    def test_download_is_capped(self):
        i = read(JAVA / 'peanuts/Installer.java')
        d = i[i.index('private static void download('):]
        d = d[:d.index('\n    }\n')]
        self.assertIn('256L << 20', d)
        self.assertLess(d.index('getResponseCode'), d.index('new FileOutputStream'))
        self.assertLess(d.index('done > cap'), d.index('out.write'))


if __name__ == '__main__':
    unittest.main()
