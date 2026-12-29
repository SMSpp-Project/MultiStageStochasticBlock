# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.0.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Added

- `get_Benders_form()` gives the nested Benders form (Birge 1985) of the
  whole tree, at any depth: each stochastic Block is a Block of the form
  with a copy of the Variable of its stage and of the stages above, coupled
  to those of the Block above, and each leaf is coupled to the copies of
  all the stages, so that a `BendersDecompositionSolver` on the root solves
  its subproblems by another one; `give_back_Benders_form()` undoes it.
  Both the baked and the shared-tree format have it, the form being built
  on the Block tree they both give

### Changed

- the coupling u - z of each copy to its master in `get_Benders_form()` is
  an equality by default, which makes the nested form the problem whatever
  the recourse, and u - z <= 0 at every stage only when bit 1 of the
  `f_static_constraints_Configuration` of the root declares the recourse
  monotone, as in `TwoStageStochasticBlock::get_Benders_form()` (it was
  u - z <= 0 always, a relaxation where the recourse is not monotone)

- the Doxygen of `get_Benders_form()` states that its coupling u - z <= 0
  is exact only under the hypothesis of monotone recourse at every stage,
  and that the nested form is a relaxation of the problem where it does
  not hold

- the inner Blocks are built on N threads when the extra Configuration of
  the BlockConfig, set before the Block is de-serialized, is a
  `SimpleConfiguration<int>` with value N > 1, no longer by the environment
  variable `MSSB_PAR_BUILD`, and the time of the build is no longer printed

- the makefiles give the shared library of the module by default, a DLL on
  Windows, as CMake does, and its objects with `SMSppSTATIC` [see
  `lib/makefile-shared` of SMS++]

- the library is kept in whoever links it by a source that calls its
  `SMSpp_force_load_` function, the tests and the tools take the static
  libraries whole by the `WHOLE_ARCHIVE` feature of CMake and copy the DLLs
  next to them only where there are any, and the installed run-time path is
  the one of `smspp_install_rpath()`, with no test on the system or on the
  compiler [see `SMSppModule.cmake` of SMS++]; CMake 3.24 or later is needed

### Fixed

- `give_back_Benders_form()` deletes the form by
  `TwoStageStochasticBlock::delete_Benders_form()`, which deletes its
  `Objective`, leaked so far, and takes its coupling rows out of the
  `Variable` of the leaves first

- the inner Blocks built on N threads are built on the calling thread, for
  the threads that the process cannot create (`std::system_error`); before,
  the process ended in `std::terminate()`

## [0.4.0] - 2026-11-16


### Fixed

- the tester uses `smspp_terminate()` of the core, with which it aborts with
  a message when `std::terminate()` is called with no exception, e.g., by the
  destructor of a `std::thread` that can still be joined, where rethrowing
  the null exception crashed

- the installed module `smspp.multistagestochasticblock` could not be
  imported, since its package gave the interface of the module the target of
  the library by its name in the build tree, which an installed package does
  not have

## [0.3.0] - 2026-11-03

### Added

- the makefiles build the C++20 module `smspp.multistagestochasticblock`
  when `SMSppMOD` is not empty (e.g., `make SMSppMOD=1`), with clang++ 16
  or later [see `lib/makefile-mod` of SMS++]

- the C++20 module `smspp.multistagestochasticblock`
  (`src/MultiStageStochasticBlock.cppm`), which exports every name that the
  headers declare at namespace scope and re-exports
  `smspp.twostagestochasticblock`, so that a source file can write `import
  smspp.multistagestochasticblock;` in place of the `#include` of the
  headers; it is built with the CMake option `SMSpp_BUILD_MODULE`, as the
  target `SMS++::MultiStageStochasticBlock_module`

### Changed

- the README leaves the channels that distribute SMS++ to the
  installation guide of the wiki (Installing-SMS++), keeping the names
  of the packages of the module

- the outer-stage probabilities are the weights of the Objective of the
  inner `TwoStageStochasticBlock` [see `Block::set_objective_weight()`],
  given in `deserialize()`, rather than being multiplied into the
  coefficients, so that each leaf counts with its joint probability

- the pipeline builds the module also with its makefiles, after CMake, and
  runs on a change of the makefiles too [see `ci/makefile` of the umbrella]

- `SMSpp_BUILD_MODULE` no longer stops the configuration when the C++20
  module cannot be built, i.e., with a CMake older than 3.28, a generator
  other than Ninja or Visual Studio, a compiler other than Clang 16 (with
  `clang-scan-deps`) or MSVC 19.34, or a module it imports that is not
  there: the option is turned off with a warning that says why, and the
  build goes on with the headers [see `cmake/CheckModule.cmake` of SMS++]

### Fixed

- on Windows, the executables that copy their DLLs next to themselves
  are linked one at a time (a job pool of Ninja), since two copies of the
  same DLL into one directory collided (e.g., with the clang++ of MSYS2)

- with the compilers of MinGW (MSYS2) the target asks whoever links it
  for the symbol that forces the module in, as with MSVC and on macOS:
  the linker imports a DLL only for the symbols asked for, so that a
  program that used none had the module left out and its classes
  missing from the factory

- `MultiStageStochasticBlock::serialize()` writes each inner `Block` with
  the weight of the Objective it has read, its outer-stage probability being
  written apart in `SubBlockProbabilities`: it wrote the weight already
  multiplied by the probability, which a `Block` written and read back had
  twice; `MSSB_test` checks the weights after a round trip on every instance

- the makefiles of the tests and of the tools build also with g++: they
  take the option that stops at the first error and the one of the
  debugging information, which clang++ and g++ spell differently
  (`-ferror-limit=1` and `-glldb` against `-fmax-errors=1` and `-ggdb`),
  from `SMSppSWERR` and `SMSppSWDBG` of `lib/makefile-OS` of SMS++

## [0.2.0] - 2026-10-09

### Added

- `get_leaf_probability( leaf )` gives the joint probability of a leaf of the
  whole tree, in the order of `get_leaf_block()`: the probability of its
  outer-stage scenario times that of the leaf in its subtree

### Changed

- the makefile asks for `-O3 -DNDEBUG` and nothing else, the macro of the
  patch for `boost::any` on macOS having no reason to be there since there is
  no `boost::any` left in the core

- whoever links the module keeps it: the classes of a module register
  themselves in the factory from a static initialiser, and a linker that
  drops what looks unused takes the registration away with it, so the target
  now tells whoever links it to keep the symbol that forces the module in,
  and on ELF, where naming the symbol is not enough, the library as a whole

### Fixed

- on macOS a program linking the module lost the classes the module
  registers in the factories when the linker dropped the library, as it
  does under `-dead_strip_dylibs`, which conda sets: the target now asks the
  linker for the symbol that forces the module in (`-u`), which ld64,
  unlike the ELF linker, counts as a use of the library

- the test of this module enters the build and the pipeline runs it: its
  directory was never added, `BUILD_TESTING` being consumed by a comment, so
  the check of the direct construction and of the registration in the factory
  was built by nobody, and it now carries the label of the module, which is
  what `ctest -L <module>` selects

## [0.1.0] - 2026-09-12

### Added

- `MultiStageStochasticBlock`, a multi-stage stochastic program as an
  aggregation of TwoStageStochasticBlock, one per scenario of the outer stage,
  tied by an outer layer of non-anticipativity constraints; the scenario tree
  is walked through the View of a MultiStageScenarioGenerator, each inner
  Block getting a View of its own, cloned from the one of the root and
  descended to its node

- the leaves of the whole tree are enumerated by flattening the subtrees, the
  sub-Block of a node being one representative of each

### Changed

- the version of the module is the git tag of its repository, or the
  VERSION.txt of a release tarball, and the shared library carries it: its
  SONAME is major.minor while the major is 0, and it is installed with an
  RPATH relative to itself, so that an installed tree keeps working wherever
  it is moved

[Unreleased]: https://gitlab.com/smspp/multistagestochasticblock/-/compare/0.4.0...develop
[0.4.0]: https://gitlab.com/smspp/multistagestochasticblock/-/compare/0.3.0...0.4.0
[0.3.0]: https://gitlab.com/smspp/multistagestochasticblock/-/compare/0.2.0...0.3.0
[0.2.0]: https://gitlab.com/smspp/multistagestochasticblock/-/compare/0.1.0...0.2.0
[0.1.0]: https://gitlab.com/smspp/multistagestochasticblock/-/tags/0.1.0
