"""Messages that tell players to select a button name one the installer has
(issue #207: after setup and launch were unified, a message still sent players
to "Set up and launch", which no longer existed)."""

from pathlib import Path
import re
import unittest

HERE = Path(__file__).resolve().parent

# Buttons that are not the installer's own: Windows' SmartScreen dialog and
# the message box that offers Retry.
OTHER_BUTTONS = {"More info", "Run anyway", "Retry"}

# Files whose text players read: the installer's messages and the readme
# that ships beside it.
MESSAGE_FILES = ("installer.py", "acquire.py", "setup_progress.py", "START-HERE.txt")


def joined_source(text):
    """Python's adjacent string literals ("... " <newline> "...") read as one
    string, so a phrase split across lines is found whole."""
    return re.sub(r'"\s*\n\s*f?"', "", text)


def installer_buttons():
    source = (HERE / "installer.py").read_text(encoding="utf-8")
    labels = set(re.findall(r'\btext="([^"]+)"', source))
    labels.update(re.findall(r'\bself\.button\([^,]+,\s*"([^"]+)"', source))
    # The primary button's captions, chosen by the setup's state.
    for line in source.splitlines():
        if re.match(r"\s*primary = ", line):
            labels.update(re.findall(r'"([^"]+)"', line))
    return labels


def selected_names(text):
    """What follows each "select X" whose X starts with a capital."""
    flat = re.sub(r"\s+", " ", joined_source(text))
    return re.findall(r"\b[Ss]elect \**([A-Z][^.;:()\"*]*)", flat)


class ButtonNameTests(unittest.TestCase):
    def test_the_installer_has_its_main_buttons(self):
        buttons = installer_buttons()
        for name in ("Set up co-op", "Install and verify", "Repair setup", "Update setup",
                     "Launch Game", "Join", "Settings and support", "Verify existing setup"):
            self.assertIn(name, buttons)
        self.assertNotIn("Set up and launch", buttons)

    def test_messages_name_only_buttons_that_exist(self):
        known = installer_buttons() | OTHER_BUTTONS
        for name in MESSAGE_FILES:
            text = (HERE / name).read_text(encoding="utf-8")
            for phrase in selected_names(text):
                with self.subTest(file=name, phrase=phrase):
                    self.assertTrue(
                        any(phrase == label or phrase.startswith(label + " ") or phrase.startswith(label + ",")
                            for label in known),
                        f'{name} tells players to select "{phrase}", but the installer has no such button')

    def test_a_retired_button_name_is_caught(self):
        known = installer_buttons() | OTHER_BUTTONS
        phrase = selected_names('"Then select Set up and launch again."')[0]
        self.assertFalse(any(phrase == label or phrase.startswith(label + " ") for label in known))


if __name__ == "__main__":
    unittest.main()
