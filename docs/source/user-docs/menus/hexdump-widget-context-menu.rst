Hexdump Widget Context Menu
==============================
.. toctree::
   :maxdepth: 1
   :glob:

   hexdump-context-menu/*

Bytes Per Row
----------------------------------------
**Description:** Select how many bytes should be displayed by Cutter in each row in the Hexdump widget.

Available options are:   
 - 1 byte
 - 2 bytes
 - 4 bytes
 - 8 bytes
 - 16 bytes
 - 32 bytes
 - Power of 2 (Auto)

Add or Rename a Flag
----------------------------------------
**Description:** Add a flag at the selected address. If the address already has a flag, this option renames it.
The option is hidden on the first address of a function, because that address already has the function's name.

**Steps:** Right-click on an address and choose ``Add flag at <address>`` or ``Rename flag "<flag>"``

**Shortcut:** :kbd:`N`

Marks
----------------------------------------
**Description:** Marks highlight a range of bytes with a name, a background color and an optional comment.

**Steps:** Right-click on a selection and choose ``Add mark``. Right-click inside an existing mark to choose ``Edit Mark`` or
``Remove Mark``.

**Shortcut:** :kbd:`M`
