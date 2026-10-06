# The coverage build must also link with --coverage (build_flags only reaches the compiler).
Import("env")  # noqa: F821  (provided by PlatformIO)

env.Append(LINKFLAGS=["--coverage"])  # noqa: F821
