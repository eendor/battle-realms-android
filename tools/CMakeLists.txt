cmake_minimum_required(VERSION 3.22)
project(battle_realms_asset_tools LANGUAGES C)
add_library(br_dcl SHARED blast_buffer.c vendor/blast/blast.c)
