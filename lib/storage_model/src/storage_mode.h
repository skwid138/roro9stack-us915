#pragma once

#include <cstdint>

// The Storage App's screens, and which of them is on top (architecture review, finding #4): one order, for
// the keys, the help panel and its title, where each used to check the App's state in an order of its own.
namespace roro::storage {

enum class View : uint8_t { Browse, Details, Name, Viewer, Editor, Maintenance, NoMemory, Share };

// What is on top: it takes the keys, and the help panel lists its keys.
enum class Layer : uint8_t {
    NoMemory,     // "Not enough memory": nothing works but leaving
    Share,        // the card shared with a browser
    Maintenance,  // Clean-up and Erase
    Editor,       // a text file being edited
    Viewer,       // a file being looked at
    Question,     // a question over the list (Delete? Replace?)
    Details,      // a file's or a folder's details
    Reading,      // a folder being read: no key does anything until it's done
    Working,      // a copy, a move, a delete or a count: Back stops it
    Name,         // a name being typed (rename, new folder)
    Browse,       // the list
};

struct Mode {
    View view = View::Browse;
    bool question = false;  // a question is open
    bool reading = false;   // a folder listing is wanted or running
    bool working = false;   // any other operation is running
};

Layer layerOf(const Mode& m);

}  // namespace roro::storage
