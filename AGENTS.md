# TrenchBroom Coding Agent Guidance

## Layout
- Apps in /app (main target: TrenchBroom), most code in libraries under /lib, shared CMake utilities in /cmake. Each target has its own CMakeLists.txt.
- Libraries usually have a <Name>LibTest target, e.g. TbMdlLibTest. Some have a <Name>TestUtilsLib with shared test helpers, sometimes tested by <Name>TestUtilsLibTest.

## Build and test
- CMake. In VS Code, prefer CMake Tools. Platform setup and dependencies: Build.md.
- Build the narrowest relevant target. For library changes, build and run <Name>LibTest.
- Tests use Catch2. Build the test target before running tests; ctest does not build.
- Run tests with `ctest --test-dir <build>/lib/<Name>/test -j` (no thread count). Every Catch2 test case is its own CTest test, so this runs them in parallel, much faster than the binary.
- To list tests or run a subset, run the binary, e.g. build/lib/TbMdlLib/test/TbMdlLibTest, with --list-tests or a Catch2 filter.

### Coverage
- Configure with `-DTB_ENABLE_GCOV=1` (gcov, GCC or Clang) or `-DTB_ENABLE_LCOV=1` (LLVM source-based, Clang only).
- gcov: build and run tests; .gcno/.gcda files appear in the build tree. LLVM: run tests with `LLVM_PROFILE_FILE=default.profraw <test-executable>`.
- When writing or reviewing tests, use the reports to find untested paths, branches, error handling and edge cases.
- If coverage analysis motivated test changes, say so in the commit message.

## Test structure
- Tests for a compilation unit go in tst_<CompilationUnit>.cpp.
- Prefer one test case per class and one section per member function. For free functions, one test case per file and one section per function.

## Code style
- Format changes with clang-format (/.clang-format), including its include order: Qt headers first.
- Don't reformat code you haven't otherwise changed.
- Follow the surrounding file's style and patterns unless there is a clear reason not to.

## Commits
Keep the history clean. Each commit is one kind of change; start its subject line with the kind's prefix:
- `Refactor:` changes structure without changing behavior. Existing tests pass with at most mechanical changes, such as renames or updated signatures.
- `Cleanup:` removes dead code, unused includes or redundant checks, or fixes style, without changing behavior.
- `Prepare:` adds functions, types or parameters that a later commit needs, with their tests, without changing behavior.
- `Test:` adds tests for existing behavior.
- `Change:` one feature or bug fix, with its tests.

If unsure whether something changes behavior, it's a `Change:`.

- Put the commits that a `Change:` builds on before it, so that it stays small and its test diff shows exactly which expectations changed.
- Put unrelated cleanups you notice in their own commit or leave them out, never in a `Change:`.
- Each commit is coherent, builds, and passes the relevant tests when practical.
- Avoid churn: don't change the same code several times in a branch when one cleaner edit works. The series should read as a clean transformation from the original state to the result.
- Keep diffs readable. If it helps, split a change to existing code into three commits: add the new code, switch existing code to it, remove the old code.
- If you don't commit yourself, hand the work over in the same order, one commit at a time.
- Commit messages explain why the change was made, in the context of the feature or bug fix, not just what changed.
