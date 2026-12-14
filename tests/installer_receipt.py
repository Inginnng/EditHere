"""Read installation results published by the Windows maintenance worker."""
import json
import time


def read_receipt(path, attempts=20):
    """Parse a receipt the maintenance worker publishes with [IO.File]::Replace.

    File.Replace briefly denies readers the destination, and an NSIS uninstaller
    keeps working after it returns, so a poll loop must treat a sharing violation
    as "not published yet" instead of as a failure.
    """
    for attempt in range(attempts):
        try:
            return json.loads(path.read_text(encoding="utf-8-sig"))
        except (FileNotFoundError, PermissionError):
            if attempt + 1 == attempts:
                raise
            time.sleep(0.05)
