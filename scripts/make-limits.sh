#!/usr/bin/env bash
cd "$(dirname "$0")/.." && { echo '// made from limits.txt by scripts/make-limits.sh; the program on the computer reads the same text'; printf 'static const char * const LIMITS_TEXT = R"LIM('; cat core/limits/limits.txt; echo ')LIM";'; } > core/limits/limits.h && cp core/limits/limits.txt home/limits.txt
