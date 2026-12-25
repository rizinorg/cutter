Building docs
=======================

This page explains the steps that are needed to build Cutter's documentation.

Requirements
------------

You will need:

* doxygen
* python3
* pip3

  * sphinx
  * breathe
  * recommonmark

On Debian-based Linux distributions, install the system packages and create a
virtual environment for the Python documentation dependencies:

.. code:: sh

   sudo apt install make doxygen python3-venv
   cd cutter/docs/
   python3 -m venv .venv
   source .venv/bin/activate
   python -m pip install sphinx breathe recommonmark

Activate the virtual environment in each new shell before building the
documentation. On Windows, activate it with ``.venv\Scripts\activate`` instead.

Then, build the documentation from the same directory:

.. code:: sh

   make html

.. tip::

   If you do not need API documentation, type ``make quick`` instead of ``make html``.
   
You can find the generated html files at ``cutter/docs/build``. Open ``cutter/docs/build/html/index.html`` with your browser to visit the index file of your local copy of the documentation.
