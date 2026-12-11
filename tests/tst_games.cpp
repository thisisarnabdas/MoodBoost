// SPDX-License-Identifier: GPL-3.0-or-later
#include <QtTest>

#include "games/Game2048Widget.h"
#include "games/MinesweeperWidget.h"
#include "games/TetrisWidget.h"
#include "games/TicTacToeWidget.h"

#include <algorithm>
#include <array>

using namespace moodboost;

namespace {

int minLocalX(int type, int rot) {
    const auto blocks = TetrisEngine::shapeBlocks(type, rot);
    int m = blocks[0].x();
    for (const QPoint& p : blocks) {
        m = std::min(m, p.x());
    }
    return m;
}

int maxLocalX(int type, int rot) {
    const auto blocks = TetrisEngine::shapeBlocks(type, rot);
    int m = blocks[0].x();
    for (const QPoint& p : blocks) {
        m = std::max(m, p.x());
    }
    return m;
}

int maxLocalY(int type, int rot) {
    const auto blocks = TetrisEngine::shapeBlocks(type, rot);
    int m = blocks[0].y();
    for (const QPoint& p : blocks) {
        m = std::max(m, p.y());
    }
    return m;
}

void verifyMinimaxNeverLoses(std::array<int, 9> board, int turnPlayer) {
    const int status = TicTacToeWidget::evaluateBoardStatus(board);
    if (status != 0) {
        // Human ('1') must never win against Minimax ('2')
        QVERIFY2(status != 1, "Minimax lost a simulated game!");
        return;
    }

    if (turnPlayer == 1) {
        // Explore every possible human move
        for (int i = 0; i < 9; ++i) {
            if (board[i] == 0) {
                auto nextBoard = board;
                nextBoard[i] = 1;
                verifyMinimaxNeverLoses(nextBoard, 2);
            }
        }
    } else {
        // AI selects optimal minimax move
        const int move = TicTacToeWidget::computeBestMoveMinimax(board, 2);
        QVERIFY(move >= 0 && move < 9);
        QCOMPARE(board[move], 0);
        board[move] = 2;
        verifyMinimaxNeverLoses(board, 1);
    }
}

} // namespace

class TestGames : public QObject {
    Q_OBJECT

private slots:
    void test2048RowMergesAndBoardMoves();
    void testTetrisSrsWallKicksAndLineClear();
    void testMinesweeperSafeFirstClickAndIterativeFloodFill();
    void testTicTacToeMinimaxCorrectnessAndUnbeatable();
};

void TestGames::test2048RowMergesAndBoardMoves() {
    // [2,2,2,2] -> [4,4,0,0] (+8)
    {
        std::array<int, 4> row{2, 2, 2, 2};
        int delta = 0;
        QVERIFY(Board2048::slideAndMergeRowLeft(row, delta));
        QCOMPARE(row, (std::array<int, 4>{4, 4, 0, 0}));
        QCOMPARE(delta, 8);
    }

    // [2,2,4,0] -> [4,4,0,0] (+4)
    {
        std::array<int, 4> row{2, 2, 4, 0};
        int delta = 0;
        QVERIFY(Board2048::slideAndMergeRowLeft(row, delta));
        QCOMPARE(row, (std::array<int, 4>{4, 4, 0, 0}));
        QCOMPARE(delta, 4);
    }

    // [4,0,4,2] -> [8,2,0,0] (+8)
    {
        std::array<int, 4> row{4, 0, 4, 2};
        int delta = 0;
        QVERIFY(Board2048::slideAndMergeRowLeft(row, delta));
        QCOMPARE(row, (std::array<int, 4>{8, 2, 0, 0}));
        QCOMPARE(delta, 8);
    }

    // Already packed with no merges -> returns false, +0
    {
        std::array<int, 4> row{2, 4, 8, 16};
        int delta = 0;
        QVERIFY(!Board2048::slideAndMergeRowLeft(row, delta));
        QCOMPARE(row, (std::array<int, 4>{2, 4, 8, 16}));
        QCOMPARE(delta, 0);
    }

    // Directional board moves: Right, Down, Up, Left
    {
        Board2048 board;
        board.grid = {{
            {{2, 2, 0, 0}},
            {{0, 4, 4, 0}},
            {{0, 0, 0, 0}},
            {{8, 0, 8, 0}}
        }};
        QVERIFY(board.move(Board2048::Direction::Right));
        QCOMPARE(board.grid[0], (std::array<int, 4>{0, 0, 0, 4}));
        QCOMPARE(board.grid[1], (std::array<int, 4>{0, 0, 0, 8}));
        QCOMPARE(board.grid[3], (std::array<int, 4>{0, 0, 0, 16}));
        QCOMPARE(board.score, 4 + 8 + 16);
        QCOMPARE(board.maxTile(), 16);
    }

    {
        Board2048 board;
        board.grid = {{
            {{2, 0, 0, 4}},
            {{2, 8, 0, 4}},
            {{4, 8, 0, 0}},
            {{0, 0, 0, 0}}
        }};
        QVERIFY(board.move(Board2048::Direction::Up));
        QCOMPARE(board.grid[0][0], 4);
        QCOMPARE(board.grid[1][0], 4);
        QCOMPARE(board.grid[0][1], 16);
        QCOMPARE(board.grid[0][3], 8);
        QCOMPARE(board.score, 4 + 16 + 8);

        QVERIFY(board.move(Board2048::Direction::Down));
        QCOMPARE(board.grid[3][0], 8);
        QCOMPARE(board.grid[3][1], 16);
        QCOMPARE(board.grid[3][3], 8);
        QCOMPARE(board.score, 4 + 16 + 8 + 8);
    }

    // Full board with no adjacent matches cannot move
    {
        Board2048 locked;
        locked.grid = {{
            {{2, 4, 2, 4}},
            {{4, 2, 4, 2}},
            {{2, 4, 2, 4}},
            {{4, 2, 4, 2}}
        }};
        QVERIFY(!locked.canMove());
        QVERIFY(!locked.move(Board2048::Direction::Left));
    }
}

void TestGames::testTetrisSrsWallKicksAndLineClear() {
    // Verify SRS wall kicks when vertical T-piece (type 3) and I-piece (type 1) are flush against x=0 and x=9
    const std::array<int, 2> testTypes = {1, 3}; // I and T
    const std::array<int, 2> verticalRots = {1, 3};

    for (int type : testTypes) {
        for (int rot : verticalRots) {
            // Left wall flush (leftmost block at x = 0)
            {
                TetrisEngine engine;
                engine.reset();
                engine.activeType = type;
                engine.rotation = rot;
                engine.pos = QPoint(-minLocalX(type, rot), 6);
                QVERIFY(!engine.collides(engine.activeType, engine.rotation, engine.pos));

                QVERIFY2(engine.tryRotateSRS(+1), "Left-wall SRS clockwise kick failed");
                QCOMPARE(engine.rotation, (rot + 1) % 4);
                QVERIFY(!engine.collides(engine.activeType, engine.rotation, engine.pos));
                for (const QPoint& b : TetrisEngine::shapeBlocks(engine.activeType, engine.rotation)) {
                    const int gx = engine.pos.x() + b.x();
                    QVERIFY(gx >= 0 && gx < TetrisEngine::kCols);
                }
            }

            // Right wall flush (rightmost block at x = 9)
            {
                TetrisEngine engine;
                engine.reset();
                engine.activeType = type;
                engine.rotation = rot;
                engine.pos = QPoint((TetrisEngine::kCols - 1) - maxLocalX(type, rot), 6);
                QVERIFY(!engine.collides(engine.activeType, engine.rotation, engine.pos));

                QVERIFY2(engine.tryRotateSRS(+1), "Right-wall SRS clockwise kick failed");
                QCOMPARE(engine.rotation, (rot + 1) % 4);
                QVERIFY(!engine.collides(engine.activeType, engine.rotation, engine.pos));
                for (const QPoint& b : TetrisEngine::shapeBlocks(engine.activeType, engine.rotation)) {
                    const int gx = engine.pos.x() + b.x();
                    QVERIFY(gx >= 0 && gx < TetrisEngine::kCols);
                }
            }
        }
    }

    // Line-clear removal verification
    {
        TetrisEngine engine;
        engine.reset();
        engine.activeType = 1; // I-piece
        engine.rotation = 0;   // horizontal
        const int yPos = (TetrisEngine::kRows - 1) - maxLocalY(engine.activeType, engine.rotation);
        engine.pos = QPoint(-minLocalX(engine.activeType, engine.rotation), yPos);

        // Fill bottom row completely except where the active I-piece sits
        for (int x = 0; x < TetrisEngine::kCols; ++x) {
            engine.board[TetrisEngine::kRows - 1][x] = 2;
        }
        for (const QPoint& b : TetrisEngine::shapeBlocks(engine.activeType, engine.rotation)) {
            const int gx = engine.pos.x() + b.x();
            const int gy = engine.pos.y() + b.y();
            engine.board[gy][gx] = 0;
        }
        // Sentinel block on row above bottom (not in active piece columns)
        engine.board[TetrisEngine::kRows - 2][TetrisEngine::kCols - 1] = 6;

        const int cleared = engine.lockAndClearLines();
        QCOMPARE(cleared, 1);
        QCOMPARE(engine.linesCleared, 1);
        // Sentinel block shifted down into bottom row
        QCOMPARE(engine.board[TetrisEngine::kRows - 1][TetrisEngine::kCols - 1], 6);
        // Row above bottom is now empty at sentinel column
        QCOMPARE(engine.board[TetrisEngine::kRows - 2][TetrisEngine::kCols - 1], 0);
    }
}

void TestGames::testMinesweeperSafeFirstClickAndIterativeFloodFill() {
    // 1) Safe first click guarantee across repeated placements
    for (int trial = 0; trial < 20; ++trial) {
        MinesweeperBoard board;
        board.reset(9, 9, 15);
        board.placeMinesSafeFirstClick(4, 4);
        QVERIFY(board.minesPlaced);
        QVERIFY(!board.cells[board.idx(4, 4)].hasMine);

        int mineCount = 0;
        for (const auto& cell : board.cells) {
            if (cell.hasMine) {
                ++mineCount;
            }
        }
        QCOMPARE(mineCount, 15);

        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                QVERIFY(!board.cells[board.idx(4 + dx, 4 + dy)].hasMine);
            }
        }
    }

    // 2) Iterative flood fill on 30x16 board: expands zero-mine pocket completely,
    //    stops cleanly at numbered boundary cells, never reveals mines or flagged cells.
    {
        MinesweeperBoard board;
        board.reset(30, 16, 0);
        board.minesPlaced = true;

        // Place a corner cluster of mines at bottom-right (x >= 27, y >= 13)
        for (int y = 13; y < 16; ++y) {
            for (int x = 27; x < 30; ++x) {
                board.cells[board.idx(x, y)].hasMine = true;
            }
        }
        board.totalMines = 9;
        board.recomputeAdjacency();

        // Flag a cell inside the open region so flood fill must leave it unrevealed
        board.toggleFlag(5, 5);
        QVERIFY(board.cells[board.idx(5, 5)].flagged);

        const int newlyRevealed = board.revealIterative(0, 0);
        // Total cells = 480; 9 mines + 1 flagged cell = 10 unrevealed cells => 470 revealed
        QCOMPARE(newlyRevealed, 30 * 16 - 9 - 1);

        QVERIFY(board.cells[board.idx(0, 0)].revealed);
        // Numbered boundary cell adjacent to mine cluster is revealed
        QVERIFY(board.cells[board.idx(26, 13)].adjacentMines > 0);
        QVERIFY(board.cells[board.idx(26, 13)].revealed);
        // Flagged cell must remain unrevealed
        QVERIFY(!board.cells[board.idx(5, 5)].revealed);
        // Mines must remain unrevealed
        for (int y = 13; y < 16; ++y) {
            for (int x = 27; x < 30; ++x) {
                QVERIFY(!board.cells[board.idx(x, y)].revealed);
            }
        }

        // Hitting a mine returns -1 and marks board.exploded
        QCOMPARE(board.revealIterative(28, 14), -1);
        QVERIFY(board.exploded);
    }
}

void TestGames::testTicTacToeMinimaxCorrectnessAndUnbeatable() {
    // 1) AI ('2') chooses immediate winning-in-1 move over blocking
    {
        const std::array<int, 9> board = {
            2, 2, 0,
            1, 1, 0,
            0, 0, 0
        };
        QCOMPARE(TicTacToeWidget::computeBestMoveMinimax(board, 2), 2);
    }

    // 2) AI ('2') blocks human ('1') winning-in-1 threat
    {
        const std::array<int, 9> board = {
            1, 1, 0,
            0, 2, 0,
            0, 0, 0
        };
        QCOMPARE(TicTacToeWidget::computeBestMoveMinimax(board, 2), 2);
    }

    // 3) Full exhaustive game tree simulation: Human ('1') tries every opening and every legal response,
    //    Minimax ('2') NEVER loses a single game.
    const std::array<int, 9> emptyBoard{};
    verifyMinimaxNeverLoses(emptyBoard, 1);
}

QTEST_MAIN(TestGames)
#include "tst_games.moc"
