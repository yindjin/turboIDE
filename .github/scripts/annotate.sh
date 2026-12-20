#!/usr/bin/env bash
# Terbitkan error compiler/CMake/linker dari log sebagai annotation GitHub,
# supaya penyebab gagal terlihat tanpa harus membuka log mentah.
for log in "$@"; do
  [ -f "$log" ] || continue
  awk -v name="$(basename "$log")" '
    function flush() {
      if (cm != "") { print "::error title=" name "::" substr(cm, 1, 900); cm = ""; if (++n >= 10) exit }
    }
    {
      if (incm) {  # blok "CMake Error": gabungkan baris-baris berindentasi
        if ($0 ~ /^[ \t]/ || $0 == "") { l = $0; gsub(/^[ \t]+/, "", l); if (l != "") cm = cm " | " l; next }
        incm = 0; flush()
      }
      if ($0 ~ /CMake Error/) { cm = $0; incm = 1; next }
      if ($0 ~ /(error|Error)[ :]|fatal error|undefined reference|unresolved external|LNK[0-9][0-9][0-9][0-9]|FAILED:/) {
        print "::error title=" name "::" substr($0, 1, 900); if (++n >= 10) exit
      }
    }
    END { flush() }
  ' "$log"
done
exit 0
