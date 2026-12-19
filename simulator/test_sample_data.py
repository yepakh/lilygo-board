import copy
import json
from pathlib import Path
import tempfile
import tkinter as tk
import unittest
from unittest.mock import patch

import main


class SampleEditorTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.path = Path(self.tmp.name) / "sample.json"
        self.original = copy.deepcopy(main.DEFAULT)
        self.path.write_text(json.dumps(self.original), encoding="utf-8")
        self.root = tk.Tk()
        self.root.withdraw()
        self.board = main.BoardSimulator.__new__(main.BoardSimulator)
        self.board.root = self.root
        self.board.data = copy.deepcopy(self.original)
        self.board.refresh = unittest.mock.Mock()
        self.data_patch = patch.object(main, "DATA", self.path)
        self.data_patch.start()
        self.error_patch = patch.object(main.messagebox, "showerror")
        self.error = self.error_patch.start()

    def tearDown(self):
        self.error_patch.stop()
        self.data_patch.stop()
        self.root.destroy()
        self.tmp.cleanup()

    def save(self, data, selected_stop):
        self.board.stop = selected_stop
        self.board.edit()
        dialog = self.root.winfo_children()[-1]
        text = next(c for c in dialog.winfo_children() if isinstance(c, tk.Text))
        text.delete("1.0", "end")
        text.insert("1.0", json.dumps(data))
        next(c for c in dialog.winfo_children() if isinstance(c, main.ttk.Button)).invoke()

    def test_invalid_other_stop_preserves_memory_and_file(self):
        for selected in (0, 1):
            for broken in ("missing_departures", "invalid_row"):
                with self.subTest(selected=selected, broken=broken):
                    value = copy.deepcopy(self.original)
                    other = value["stops"][1 - selected]
                    if broken == "missing_departures":
                        del other["departures"]
                    else:
                        del other["departures"][0]["destination"]
                    before = self.path.read_bytes()
                    self.save(value, selected)
                    self.assertEqual(self.board.data, self.original)
                    self.assertEqual(self.path.read_bytes(), before)
                    self.assertTrue(self.error.called)
                    self.board.refresh.assert_not_called()

    def test_valid_edit_is_saved_and_refreshed(self):
        value = copy.deepcopy(self.original)
        value["stops"][1]["name"] = "New stop"
        self.save(value, 0)
        self.assertEqual(self.board.data, value)
        self.assertEqual(json.loads(self.path.read_text(encoding="utf-8")), value)
        self.board.refresh.assert_called_once()
        self.error.assert_not_called()

if __name__ == "__main__":
    unittest.main()
