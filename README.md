<div align="center">
<h1>🌹 Rose</h1>
</div>

Rose is an experimental classical chess and <a href="https://en.wikipedia.org/wiki/Fischer_random_chess">chess960</a> engine.
Most notably, Rose is the first engine to utilise <a href="https://87flowers.com/byteboard-attack-tables-1/">SIMD-accelerated attack tables</a>.

Rose makes heavy use of SIMD; it relies on AVX512 for performance. Performance on other microarchitectures is not a focus of this project.

Rose is capable of communicating over both the <a href="https://en.wikipedia.org/wiki/Universal_Chess_Interface">Universal Chess Interface (UCI)</a> protocol
and the <a href="https://www.gnu.org/software/xboard/engine-intf.html">Chess Engine Communication Protocol (CECP/Xboard)</a>,
although UCI is the preferred protocol.

The Rose project prides itself in only using original self-generated training data for its neural networks.

## Releases

For official releases, please visit: https://github.com/87flowers/Rose/releases

We recommend using the AVX512 build for your operating system if you have a CPU that supports it, as this would be the fastest.
You can get a speed comparison by running `bench` on each downloaded executable.

## Strength

| Version         | [COPE DFRC][cope-dfrc] | [COPE Rapid][cope-rapid] | [COPE Bullet][cope-bullet] | [CCRL FRC][ccrl-frc] | [CCRL 40/15][ccrl-4015] |
|:---------------:|:----------------------:|:------------------------:|:--------------------------:|:--------------------:|:-----------------------:|
| [1.1.0][v1-1-0] | 3608                   | 3526                     | 3532                       | 3893                 |                         |
| [1.0.1][v1-0-1] | 3530                   | 3500                     | 3467                       | 3793                 | 3464                    |

[cope-dfrc]: https://cope-chess.live/ratings/dfrc-all-round-rapid
[cope-rapid]: https://cope-chess.live/ratings/all-round-rapid
[cope-bullet]: https://cope-chess.live/ratings/all-round-bullet
[ccrl-frc]: https://computerchess.org.uk/404FRC/
[ccrl-4015]: https://computerchess.org.uk/4040/cgi/compare_engines.cgi?class=Single-CPU+engines&only_best_in_class=on&num_best_in_class=1&print=Rating+list

[v1-1-0]: https://github.com/87flowers/Rose/releases/tag/1.1.0
[v1-0-1]: https://github.com/87flowers/Rose/releases/tag/1.0.1

## Building Rose

Building requires Make and a C++26 compiler. Clang is the recommended compiler, and GCC support is not guaranteed.

Run the command
```
make -j rose
```
in the root directory to build a `./rose` executable. The current network will be automatically downloaded.

If you are building on Windows, using MSYS2 (UCRT64) is recommended.
Rose is regularly tested to build with the `mingw-w64-ucrt-x86_64-clang`, `mingw-w64-ucrt-x86_64-git`, and `mingw-w64-ucrt-x86_64-lld` packages installed.

## Non-standard UCI commands

* `wait`: Waits for the current search to complete before continuing.
* `bench`: Runs a search benchmark on a built-in list of positions, to provide a search fingerprint.
* `perft <depth>`: <a href="https://www.chessprogramming.org/Perft">Counts all leaf nodes</a> to the specified depth from the current position.
* `moves [<move>]*`: Make the specified list of moves on the current position.
* `d`: Print the current position as an ASCII board.
* `getposition`: Print the current position as a UCI command.
* `dumpposition`: Dumps internal position structure information.
* `hashstack`: Prints the current hash stack, which is used for repetition detection.
* `xboard`: Switch to CECP mode.

## Non-standard Xboard commands

* `wait`: Waits for the current search to complete before continuing.
* `getposition`: Print the current position as a UCI command.
* `dumpposition`: Dumps internal position structure information.
* `hashstack`: Prints the current hash stack, which is used for repetition detection.
* `uci`: Switch to UCI mode.

## Acknowledgements

* Members of the Stockfish, Engine Programming, and Alpha-Beta discords, for being a helpful and fun community to be a part of.
* The many public available open-source chess engines.
* Authors of <a href="https://github.com/yukarichess/yukari">Yukari</a>, for ideas, hardware, and support.
* Authors of <a href="https://github.com/codedeliveryservice/Reckless">Reckless</a>,
             <a href="https://github.com/JonathanHallstrom/pawnocchio">pawnocchio</a>,
             <a href="https://github.com/cosmobobak/viridithas">viridithas</a>,
             <a href="https://github.com/Ciekce/Stormphrax">Stormphrax</a>,
             <a href="https://github.com/Aethdv/Soul">Soul</a>,
             <a href="https://github.com/official-clockwork/Clockwork">Clockwork</a>, and many others.
* <a href="https://github.com/jw1912">jw1912</a> for <a href="https://github.com/jw1912/bullet">bullet</a>, used to train the NNUE networks.
* The excellent <a href="https://github.com/fmtlib/fmt">{fmt}</a> library, used in this project.

## License

This project is licensed under the GNU Affero General Public License version 3. See the LICENSE file for more information.
