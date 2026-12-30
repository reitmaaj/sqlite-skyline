set shell := ["sh", "-eu", "-c"]

cc := "cc"
cflags := "-std=c89 -pedantic -Wall -Wextra -Werror -fPIC -O2"
ldflags := "-shared"

build:
    {{cc}} {{cflags}} -Isrc src/sqlite_skyline.c src/skyline_parse.c {{ldflags}} -o sqlite_skyline.so

examples: build
    sh examples/run_examples.sh

smoke: build
    sh test/smoke.sh

test: smoke

# Independent oracle, using only Python 3 and its SQLite module.
reference: build
    python3 test/reference.py ./sqlite_skyline.so

lint:
    {{cc}} {{cflags}} -Isrc -c src/sqlite_skyline.c -o /tmp/sqlite_skyline.o
    {{cc}} {{cflags}} -Isrc -c src/skyline_parse.c -o /tmp/skyline_parse.o
    shellcheck -s sh test/*.sh examples/*.sh
    shellcheck -s bash test/*.sh examples/*.sh

complexity:
    -lizard src/

release: test
    mkdir -p dist
    cp sqlite_skyline.so dist/
    cp README CHANGELOG.md VERSION dist/
    tar -czf dist/sqlite-skyline-$(cat VERSION)-linux-x86_64.tar.gz -C dist sqlite_skyline.so README CHANGELOG.md VERSION
