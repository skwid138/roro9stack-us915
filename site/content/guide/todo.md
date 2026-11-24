+++
title = "ToDo"
description = "Lists on the SD card, as Markdown task lists: checked with a key, edited as text."
weight = 13
[extra]
group = "Local"
tag = "ToDo"
screens = ["todo.png"]
+++

**ToDo** keeps lists in `/todo` on the SD card, one file each, as Markdown task lists: the first line is the title, then an item a line. They are ordinary `.md` files, the same in Obsidian, on GitHub or in any editor:

```
# Groceries
- [ ] Milk
- [x] Bread

## Fruit
- [ ] Apples
```

## The lists

Each list shows its title and how many of its items are checked (`3/7`), newest first. <kbd>n</kbd> starts a new one, <kbd>Enter</kbd> opens one, <kbd>r</kbd> renames its file and <kbd>d</kbd> deletes it, after asking.

## Check mode

A list opens with its title at the top and its items, each with a box. <kbd>Enter</kbd> or <kbd>Space</kbd> checks the item chosen, or unchecks it, and the list is saved at once. A checked item stays where it was, ticked and struck through. Lines that aren't items, a `## Fruit` heading or a plain line, are shown between them, with nothing to check.

<kbd>c</kbd> clears the checked items, after asking: they go from the list.

## Edit mode

<kbd>e</kbd> opens the list's text in the [Notes](/guide/notes/) editor, at the line chosen, and Back saves it and returns to check mode. One thing is different: **<kbd>Enter</kbd> starts each new line with a box** (`- [ ] `), after the title and after any line. <kbd>Enter</kbd> on an item still empty takes its box away instead, for a heading or a plain line. A new list opens with `# ` ready for its title, and its file is named after it (`groceries.md`).

The editor saves by itself, as in Notes. A list over 32 KB can only be edited.

## The keys, as the device lists them

{{ keys(scopes=["todo", "todo-check", "notes-editor"]) }}
