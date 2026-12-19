# tests

PC tests for `common/` and `engine/`. Plain C++17 with a small runner, no libraries.

Run from the repo root, with g++ on the PATH:

```
mkdir -p build
g++ -std=c++17 -O1 -g -static -Icommon tests/*.cpp common/*.cpp -o build/qsid_tests
./build/qsid_tests
```

- `./build/qsid_tests frame` runs only the tests with `frame` in the name.
- The exit code is 0 only if every test passed.

## Proving the tests can fail

`python3 tests/mutate.py` plants one known bug at a time in a copy of the source and checks that the test made for it goes red. Add a line to its `BUGS` list with every new test. Use `--cxx` if g++ is not on the PATH, and a name to run only some of them.
