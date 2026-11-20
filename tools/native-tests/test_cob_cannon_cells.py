"""Exercise the production cell chains when both halves of a cannon overlap other plants."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class CobCannonCellTests(unittest.TestCase):
    @unittest.skipUnless(os.environ.get("PVZ_TEST_CXX"), "Set PVZ_TEST_CXX to a C++ compiler")
    def test_removal_restores_both_cells(self):
        source = (ROOT / "pvzPerf/Lawn/Board.cpp").read_text(encoding="utf-8")
        start = source.index("constexpr uint16_t PLANT_CELL_NEXT_NONE")
        bucket_end = source.index("\n}", source.index("PlantCellBucket& ThePlantCellBucket()", start)) + 2
        insert = source.index("void Board::InsertCellChain(")
        remove_end = source.index("\n}", source.index("void Board::RemoveCellChain(", insert)) + 2
        probe = """
#include <cassert>
#include <cstdint>
#include <initializer_list>
#include <cstring>
constexpr int PLANT_POOL_CAPACITY = 8;
constexpr int MAX_GRID_SIZE_X = 9, MAX_GRID_SIZE_Y = 6, PLANT_CELL_COUNT = 4;
struct Board {
    void InsertCellChain(int, int, int, unsigned);
    void RemoveCellChain(int, int, int, unsigned);
};
""" + source[start:bucket_end] + "\n" + source[insert:remove_end] + """
int main() {
    Board board;
    auto& bucket = ThePlantCellBucket();
    for (int left = 0; left < MAX_GRID_SIZE_X - 1; ++left) {
        for (unsigned cannon : {0u, 1u, 2u}) {
            bucket.Clear();
            const unsigned kernelLeft = (cannon + 1) % 3;
            const unsigned kernelRight = (cannon + 2) % 3;
            board.InsertCellChain(2, left, 1, kernelLeft);
            board.InsertCellChain(2, left + 1, 1, kernelRight);
            board.InsertCellChain(2, left, 1, cannon);
            board.InsertCellChain(2, left + 1, 1, cannon);
            board.RemoveCellChain(2, left, 1, cannon);
            board.RemoveCellChain(2, left + 1, 1, cannon);
            assert(bucket.mCells[2][left][1] == kernelLeft);
            assert(bucket.mCells[2][left + 1][1] == kernelRight);
            board.RemoveCellChain(2, left, 1, kernelLeft);
            board.RemoveCellChain(2, left + 1, 1, kernelRight);
            assert(bucket.mCells[2][left][1] == PLANT_CELL_NEXT_NONE);
            assert(bucket.mCells[2][left + 1][1] == PLANT_CELL_NEXT_NONE);
        }
    }
}
"""
        compiler = os.environ["PVZ_TEST_CXX"]
        with tempfile.TemporaryDirectory(prefix="pvz-cob-cells-") as directory:
            directory = Path(directory)
            cpp = directory / "probe.cpp"
            cpp.write_text(probe, encoding="utf-8")
            exe = directory / "probe.exe"
            if Path(compiler).name.lower() == "cl.exe":
                args = [compiler, "/nologo", "/utf-8", "/EHsc", str(cpp), f"/Fe{exe}"]
            else:
                args = [compiler, "-std=c++17", str(cpp), "-o", str(exe)]
            subprocess.run(args, cwd=directory, check=True, timeout=60)
            subprocess.run([exe], cwd=directory, check=True, timeout=10)


if __name__ == "__main__":
    unittest.main()
