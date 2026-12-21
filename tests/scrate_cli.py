"""Exercise the pip entry point from the checkout without requiring a global install."""
from pathlib import Path
import sys

_tools = Path(__file__).resolve().parents[1] / "tools"
SCRATE = [sys.executable, "-c",
          f"import sys; sys.path.insert(0, {str(_tools)!r}); from scrate import main; sys.exit(main())"]
