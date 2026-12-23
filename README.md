# ***IrrCry Editor*** - an Cryengine - Oriented Game Editor for Irrlicht 1.8.5

![IrrCry Editor Symbol](./doc/IrrCryEditorIcon.png "IrrCry Editor")

## Why Creating IrrCryEditor?
The ***IrrCry Editor***  was created to develop games for older hardware, such as the Nvidia Kepler architecture. I use it on on Windows 11.

## What it can do:

* Plugins
* Events
* 3D Editor
* 2D Editor
* Scripting (lua)
* Graph editor for: Materials, Flow
* Animation time line
* Level Support
* Game export (Windows, Macos, Linux) via MS Visual Studio
* Asset Export

## A sentence to Updates...
***I*** Plan to Update the game editor (***IrrCry Editor***), when ever I need it, so build fix yourself and use the ZLIB license to build this engine to your own needs. I think for a game engine / editor its the safest to complete it when you make a game for experience and real - needed updates or additional functions. To make it simpler I also added the plugin system.
So lets say:
You can customize it and build it to ***your*** needs.
I build it for my own needs, the 2,5 ghz intel core i5 and nivida geforce gt 650m. Year, my laptop ***is OLD! So what!*** By the way: Genshin works also on this you know? (If it isn't for the miserable fps... I think it around 20, mayby 30? idk...)


### AI-Assisted Development

This project is developed with assistance from generative AI tools.
AI is used as a development aid for selected tasks, including code generation, debugging, refactoring, documentation, implementation and icon generation support.
Project architecture, technical direction, feature requirements and final integration decisions are maintained by the project maintainer.
AI-assisted contributions are reviewed and tested before being accepted into the project.
The project is maintained as an independent software development effort. AI assistance does not replace project ownership, technical responsibility or maintenance.

## Building this Project:
To build this project, you need to install Qt6 and the Nvidia CUDA Toolkit (version 10.1 is recommended, but others may also work). You can also customize the imports.cmake file. I used MS Visual Studio 2022 with the CUDA Toolkit 10.1 on Windows.  Note that you must build the patch for the Nvidia CUDA Toolkit 10.1 for MS VS (MS Visual Studio 2022) yourself.
The rest is simply a matter of selecting the preset and features you will use. I recommend building with all of them for future use: 'Build it once, use it many times.'
 