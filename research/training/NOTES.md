# Training Levels (game 1.0.2.1)
The unnamed natives 0x0CDE8ACB5D22736D (character hash -> character id), 0x5BEA2E0B99571F5A (get a base rank) and
0xC9441974E6FA0BD7 (set one) sit beside GET_ATTRIBUTE_RANK / SET_ATTRIBUTE_BASE_RANK in the executable and take the
same attribute numbers, for a character instead of a ped:
| 14 | weight (40 / 60 / 80 / 100 for the four tiers) |
| 29 | muscle: Jason 40 / 60 / 80 / 100, Lucia 40 / 60 / 80 / 90, and 100 at her special level |
| 30 | max health |
| 31 | max stamina |

The story profile (story000.rpf entry 715) lists an award item per level: a regular strength gain / loss is
901F1EC7 / E327A79D, cardio D7EDE5EB / EF46A57B. Shared 3DCECF moves the maximum by the item's value, +10 or -10, on
attribute 30 (strength) or 31 (cardio). A level written straight into the record skips that settlement, so Kerosene
