#pragma once

#include "Board.h"
#include <bit>
#include <cstdint>

// Effects on an earlier pool slot can kill later plants in the same square.
template <class Action>
inline void ForEachLivePlantPlantedAt(Board& board, int col, int row, Action&& action)
{
    constexpr unsigned int bitsPerWord = 64;
    std::uint64_t slots[(PLANT_POOL_CAPACITY + bitsPerWord - 1) / bitsPerWord]{};
    for (int layer = 0; layer < PLANT_CELL_COUNT; ++layer)
    {
        for (Plant* plant = board.GetCellPlant(row, col, layer); plant; plant = board.NextCellPlant(plant, col))
        {
            if (plant->mPlantCol != col || plant->mDead)
                continue;
            const unsigned int slot = board.PlantSlotOf(plant);
            slots[slot / bitsPerWord] |= std::uint64_t{1} << (slot % bitsPerWord);
        }
    }

    unsigned int base = 0;
    for (auto word : slots)
    {
        while (word)
        {
            Plant* plant = board.PlantAtSlot(base + std::countr_zero(word));
            if (!plant->mDead)
                action(*plant);
            word &= word - 1;
        }
        base += bitsPerWord;
    }
}
