typedef struct Point {
    uint8_t x;
    uint8_t y;
} Point;

typedef union Tag {
    uint8_t bytes[2];
    uint16_t value;
} Tag;

typedef struct Board {
    Point points[2];
    uint8_t grid[2][2];
    Tag tag;
} Board;

typedef struct MapInfo {
    const char name[7];
    const uint8_t *tiles;
    uint8_t width;
    uint8_t height;
    uint8_t laps;
} MapInfo;

Board boards[2] = {
    {{{1, 2}, {3}}, {{4, 5}, {6}}, {{7, 8}}},
    {{{9}, {10, 11}}, {{12}}, {{13}}}
};

uint8_t flat_grid[2][2] = {21, 22, 23, 24};
Point global_points[2] = {{1, 2}, {3}};
Tag global_tag = {{7, 8}};
const uint8_t map_a[4] = {1, 2, 3, 4};
const uint8_t map_b[4] = {5, 6, 7, 8};
const MapInfo map_info[2] = {
    {"O RING", map_a, 2, 2, 3},
    {"LONG  ", map_b, 2, 2, 1}
};

uint32_t main(void)
{
    Board local = {
        {{31}, {32, 33}},
        {{34}, {35}},
        {{36}}
    };
    Point local_points[2] = {{41}, {42, 43}};
    uint8_t local_grid[2][2] = {{14}, {15}};
    uint8_t copied_map[4];

    if (global_points[0].x != 1 || global_points[0].y != 2 ||
        global_points[1].x != 3 || global_points[1].y != 0)
        return 1;

    if (global_tag.value != 0x0708)
        return 2;

    if (flat_grid[0][0] != 21 || flat_grid[0][1] != 22 ||
        flat_grid[1][0] != 23 || flat_grid[1][1] != 24)
        return 3;

    if (local_grid[0][0] != 14 || local_grid[0][1] != 0 ||
        local_grid[1][0] != 15 || local_grid[1][1] != 0)
        return 4;

    if (local_points[0].x != 41 || local_points[0].y != 0 ||
        local_points[1].x != 42 || local_points[1].y != 43)
        return 5;

    if (map_info[0].name[0] != 'O' || map_info[1].name[0] != 'L')
        return 6;
    if (map_info[0].tiles[3] != 4 || map_info[1].tiles[0] != 5)
        return 7;
    if (map_info[1].width != 2 || map_info[1].height != 2 || map_info[1].laps != 1)
        return 8;
    for (int i = 0; i < 4; i++)
        copied_map[i] = map_info[1].tiles[i];
    if (copied_map[0] != 5 || copied_map[3] != 8)
        return 9;

    return 0;
}
