"""Projects participating in shared Lib validation and AUR publication."""

CONSUMERS = ("files", "shell")
# Shell's own development CI still uses the shared workflow.
ACTIVE_CONSUMERS = ("files",)
ACTIVE_PROJECTS = ("lib", *ACTIVE_CONSUMERS)
