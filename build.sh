#!/bin/sh
# Fase 1 automatizada. Uso: ./build.sh <Driver.ipa | zip | parte.001 parte.002 ...> [-o saida]
# Requisitos: python3, llvm-objdump (LLVM), clang ou gcc.
exec python3 -I "$(dirname "$0")/tools/build.py" "$@"
