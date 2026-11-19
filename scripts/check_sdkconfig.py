# The framework is what platformio.ini says (ADR 0006, ADR 0012): every setting custom_sdkconfig asks for
# must be in the sdkconfig Kconfig resolved, sdkconfig.<env>, with that value. Kconfig drops a setting
# whose dependencies aren't met, or that can't be set at all, without a word. A setting that differs fails
# the build, unless KNOWN names it and says why the framework decides otherwise.
#
# Run after the link, not when the script is loaded: sdkconfig.<env> is written by the framework's rebuild,
# which comes later, and until then it is missing (a clean build) or the previous settings' (a changed one).
import os

Import("env")  # noqa: F821  (provided by PlatformIO)

# Settings asked for that Kconfig is known to override, and why (ESP-IDF 5.5.5's Kconfig files).
KNOWN = {
    "CONFIG_ESP_TIMER_IN_IRAM": "settable only with CONFIG_SPI_FLASH_AUTO_SUSPEND, which is off (esp_timer/Kconfig, ADR 0012)",
    "CONFIG_LIBC_MISC_IN_IRAM": "settable only with CONFIG_SPI_FLASH_AUTO_SUSPEND, which is off (newlib/Kconfig)",
}


def settings(lines):
    """{key: value} from sdkconfig lines; "# CONFIG_X is not set" is n, quotes are dropped."""
    found = {}
    for line in lines:
        line = line.strip()
        if line.startswith("# CONFIG_") and line.endswith(" is not set"):
            found[line[2:-len(" is not set")]] = "n"
        elif line.startswith("CONFIG_") and "=" in line:
            key, value = line.split("=", 1)
            found[key.strip()] = value.strip().strip('"')
    return found


def check(target, source, env):
    path = os.path.join(env.subst("$PROJECT_DIR"), "sdkconfig." + env.subst("$PIOENV"))
    if not os.path.isfile(path):
        print("check_sdkconfig: %s is missing: the framework wasn't rebuilt from custom_sdkconfig" % path)
        return 1
    asked = settings(line.split(";", 1)[0] for line in env.GetProjectOption("custom_sdkconfig", "").splitlines())
    with open(path) as f:
        resolved = settings(f)
    differ = [k for k in sorted(asked) if resolved.get(k, "(missing)") != asked[k]]
    for key in differ:
        why = KNOWN.get(key, "NOT EXPECTED")
        print("check_sdkconfig: %s=%s asked, %s resolved: %s" % (key, asked[key], resolved.get(key, "(missing)"), why))
    wrong = [k for k in differ if k not in KNOWN]
    if wrong:
        print("check_sdkconfig: %d of custom_sdkconfig's settings aren't in %s: %s"
              % (len(wrong), os.path.basename(path), " ".join(wrong)))
        return 1
    print("check_sdkconfig: %d settings as custom_sdkconfig asks, %d the framework overrides as KNOWN says"
          % (len(asked) - len(differ), len(differ)))
    return 0


env.AddPostAction("$BUILD_DIR/${PROGNAME}.elf", check)  # noqa: F821
# A change to KNOWN links again, so that it is checked: nothing else here would make the firmware out of date.
env.Depends("$BUILD_DIR/${PROGNAME}.elf", os.path.join(env.subst("$PROJECT_DIR"), "scripts", "check_sdkconfig.py"))  # noqa: F821
