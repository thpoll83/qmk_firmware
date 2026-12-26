"""layout_log.yaml: today's log is complete, and each kind of missing reason is reported."""
import copy
import os
import sys
import unittest

LANG = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path[:0] = [LANG, os.path.join(LANG, "scripts")]
try:
    import yaml  # noqa: F401
except ImportError as ex:
    raise unittest.SkipTest("needs PyYAML") from ex
import check_layout_log as check  # noqa: E402


class LayoutLogTest(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        cls.log = check.load("layout_log.yaml")
        cls.contract = check.load("os_layouts.yaml")
        cls.typed = check.load("os_typed.yaml")

    def setUp(self):
        self.now = copy.deepcopy(self.log)
        self.later = copy.deepcopy(self.contract)
        self.newest = self.log["versions"]["macos"][-1]["version"]

    def _add(self, tag, system, **entry):
        base = {"date": "2027-01-31", "tested": self.newest, "why": "a test"}
        self.now["layouts"].setdefault(tag, {}).setdefault(system, []).append({**base, **entry})

    def _unlogged(self, typed=None):
        return check.unlogged(self.now, self.later, typed or self.typed, self.log, self.contract, self.typed)

    def test_the_log_fits_the_layouts(self):
        self.assertEqual(check.problems(self.log, self.contract), [])

    def test_a_layout_that_the_log_does_not_name(self):
        self.later["languages"]["he-IL"]["macos"]["source"] = "Hebrew-QWERTY"
        self.assertIn("he-IL macos", "".join(check.problems(self.log, self.later)))

    def test_going_back_needs_a_reason(self):
        self.later["languages"]["he-IL"]["macos"]["source"] = "Hebrew"
        self._add("he-IL", "macos", **{"from": "Hebrew-PC", "to": "Hebrew"})
        self.assertIn("goes back to Hebrew", "".join(check.problems(self.now, self.later)))
        entry = self.now["layouts"]["he-IL"]["macos"][-1]
        for back, count in (("it looks better", 1), ("maintainer: yes", 1),
                            ("maintainer 2027-01-31: the letters first", 0),
                            ("newer version: Hebrew-PC is gone", 0)):
            entry["back"] = back
            self.assertEqual(len(check.problems(self.now, self.later)), count, back)

    def test_an_entry_needs_a_date_a_reason_and_a_tested_version(self):
        for part, value in (("date", None), ("why", " "), ("tested", "macOS 99")):
            log = copy.deepcopy(self.log)
            log["layouts"]["he-IL"]["macos"][-1][part] = value
            self.assertEqual(len(check.problems(log, self.contract)), 1, part)

    def test_a_version_needs_its_date_and_how_it_was_read(self):
        for part in ("date", "how", "changed"):
            log = copy.deepcopy(self.log)
            del log["versions"]["linux"][-1][part]
            self.assertEqual(len(check.problems(log, self.contract)), 1, part)

    def test_a_changed_layout_without_an_entry(self):
        self.assertEqual(self._unlogged(), [])
        self.later["languages"]["de-DE"]["macos"]["source"] = "Austrian"
        self.assertIn("de-DE macos", "".join(self._unlogged()))
        self._add("de-DE", "macos", **{"from": "German", "to": "Austrian"})
        self.assertEqual(self._unlogged(), [])

    def test_an_earlier_entry_stays(self):
        entry = self.now["layouts"]["he-IL"]["macos"][0]
        entry["why"] = "better words"
        self.assertEqual(self._unlogged(), [])
        entry["from"] = "Hebrew-QWERTY"
        self.assertIn("layouts, he-IL macos", "".join(self._unlogged()))
        del self.now["layouts"]["he-IL"]
        self.now["versions"]["windows"].pop()
        self.assertEqual(len(self._unlogged()), 2)

    def test_changed_characters_without_a_new_version(self):
        typed = dict(self.typed, macos=dict(self.typed["macos"]))
        name = self.contract["languages"]["de-DE"]["macos"]["source"]
        typed["macos"][name] = copy.deepcopy(typed["macos"][name])
        typed["macos"][name]["keys"]["KC_A"][0] = "x"
        self.assertIn(f"macos: {name}", "".join(self._unlogged(typed)))
        self.now["versions"]["macos"].append({"version": "macOS 99", "date": "2027-01-31", "how": "x", "changed": "x"})
        self.assertEqual(self._unlogged(typed), [])


if __name__ == "__main__":
    unittest.main()
