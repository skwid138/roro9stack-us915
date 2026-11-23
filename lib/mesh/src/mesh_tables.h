#pragma once

// MeshCore's table sizes, defined once (the re-check of 2026-11-19, item 15: four copies, and upstream silently
// takes 32 contacts and 16 connections when one is missing). 24 nodes in RAM (M4, Q297, Q313); Public and 7 more
// channels (Q298); one connection (a room server's login, M6). They change upstream's classes' layout
// (lib/meshcore_upstream/src/helpers/BaseChatMesh.h), so every file must see the same: both builds give this
// header to every file (-include: idf/CMakeLists.txt, platformio.ini). Plain defines, for C files too.
#define MAX_CONTACTS 24
#define MAX_GROUP_CHANNELS 8
#define MAX_CONNECTIONS 1
