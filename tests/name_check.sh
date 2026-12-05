#!/bin/bash
# Kanna follows the style of vintage hardware but uses no real product or company name anywhere: not in a
# file, not in a commit message. This fails the build if one slips in. The names are put together from
# pieces here so that this file does not contain them itself.
a='Pul'; b='EQP'; c='MEQ'; d='Pulse Tech'; e='Tele'; f='Fair'
pat="${a}tec|${b}-?1|${c}-?5|${d}niques|${e}tronix|${f}child"
if git grep -nIiE "$pat" -- . ; then echo "name check failed (files)"; exit 1; fi
if git log --format=%B | grep -niE "$pat"; then echo "name check failed (commit messages)"; exit 1; fi
echo "name check passed"
