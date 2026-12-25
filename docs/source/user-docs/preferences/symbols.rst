Symbols Options
===============

**Description:** Configure where Cutter gets additional debugging symbols from.

**Steps to open:** ``Edit -> Preferences -> Analysis -> Symbols``

PDB
---
- **Import PDB:** Select a local PDB file. It is loaded when ``Analyze Program`` is clicked.
- **PDB Server:** Server used to download PDB files.

**Configuration variable:** ``pdb.server``

Debuginfod
----------
Enable debuginfod and set the URLs of the servers to query. These options are also available in the "Load Options"
dialog, under "Advanced options".

**Configuration variables:** ``bin.dbginfo.debuginfod``, ``bin.dbginfo.debuginfod_urls``
