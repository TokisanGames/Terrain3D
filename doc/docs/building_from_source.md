Building from Source
====================

If you wish to use more recent builds without building from source, see [Nightly Builds](nightly_builds.md).

## 1. Install dependencies

Follow Godot's instructions to set up your system to build Godot. You don't need the Godot source code, so stop before then. You only need the build tools, specifically `scons`, `python`, a compiler, and any other tools these pages identify. They provide easy installation instructions.

* [Windows](https://docs.godotengine.org/en/latest/engine_details/development/compiling/compiling_for_windows.html)
* [Linux/BSD](https://docs.godotengine.org/en/latest/engine_details/development/compiling/compiling_for_linuxbsd.html)
* [macOS](https://docs.godotengine.org/en/latest/engine_details/development/compiling/compiling_for_macos.html)


## 2. Download this repository

You can either grab the zip file, or clone it on the command line. Only type in the commands after the $ prompts.

```
$ git clone git@github.com:TokisanGames/Terrain3D.git

Cloning into 'Terrain3D'...
Enter passphrase for key:
remote: Enumerating objects: 125, done.
remote: Counting objects: 100% (125/125), done.
remote: Compressing objects: 100% (79/79), done.
remote: Total 125 (delta 56), reused 94 (delta 36), pack-reused 0
Receiving objects: 100% (125/125), 42.20 KiB | 194.00 KiB/s, done.
Resolving deltas: 100% (56/56), done.
```


## 3. Initialize the submodule repository

```
$ cd Terrain3D

Terrain3D$ git submodule init
Submodule 'godot-cpp' (https://github.com/godotengine/godot-cpp.git) registered for path 'godot-cpp'

Terrain3D$ git submodule update
Cloning into 'C:/GD/Terrain3D/godot-cpp'...
Submodule path 'godot-cpp': checked out '9d1c396c54fc3bdfcc7da4f3abcb52b14f6cce8f'

```

You should see files in the godot-cpp directory.


## 4. Identify the appropriate godot-cpp API version

The checked out version of the godot-cpp submodule needs to support the version of your Godot Engine build. Use at least the minimum Godot version in the release notes for the version of Terrain3D you're using. Then the default godot-cpp API is fine for most of you, and you can proceed to the next step.

As of godot-cpp v10 (Sept 2026), you may now specify the API version you build against. Using older API versions with newer engines is fine.

In the Terrain3D repository, we build against an older API version for broader compatibility. But when building yourself you may use any version you like.

The only reason you would need to use a newer API is if you had a fork of Terrain3D and needed to access a new function only available in a newer engine version. Otherwise upgrading is unnecessary.

If you wish to update godot-cpp, you can check out master or any branch or tag:

```
Terrain3D$ cd godot-cpp

Terrain3D/godot-cpp$ git checkout master
Previous HEAD position was 507ed9d Merge pull request #2035 from dsnopek/v10-not-beta-anymore
Switched to branch 'master'
Your branch is up to date with 'origin/master'.

Terrain3D/godot-cpp$ git pull
Already up to date.

Terrain3D/godot-cpp$ cd ..
```

Then add `api_version=4.7` to the scons command below to specify your desired godot API to build against.


## 5. Build the extension

By default `scons` will build the debug library which works for the editor and debug exports. You can add `target=template_release` to build the release version. 

```
# To build the debug library
Terrain3D$ scons

# To build both debug and release libraries sequentially (bash command line)
Terrain3D$ scons && scons target=template_release

```

Upon success you should see something like this at the end:

```
Creating library project\addons\terrain_3d\bin\libterrain.windows.debug.x86_64.lib and object project\addons\terrain_3d\bin\libterrain.windows.debug.x86_64.exp
scons: done building targets.
```


## 6. Set up the extension in Godot

1. Build Terrain3D, then ensure binary libraries exist in `project/addons/terrain_3d/bin`.
2. If you've built for any platforms or architechtures we don't ship versions for, add or uncomment an entry in `project/addons/terrain_3d/terrain.gdextension` for your binary.
3. Run Godot with the console executable so you can see any error messages.
4. In the Project Manager, import the project found in `project` and open it. Restart when it prompts.
5. In `Project / Project Settings / Plugins`, ensure that Terrain3D is enabled.
6. Select `Project / Reload Current Project` to restart once more.
7. If the demo scene doesn't open automatically, open `demo/Demo.tscn`. You should see a terrain. Run the scene by pressing `F6`. 

Close godot before rebuilding again.

Continue with the remaining [installation instructions](installation.md#in-your-own-scene).


## Other Build Options

The `scons` build system has additional useful options. These come from the GDExtension template we are using, so some options may not be supported or work properly for this particular plugin. e.g. The platform.


### Debug Symbols

Build the extension with debug symbols. See [debugging](#debugging-the-source-code) below.
```
scons dev_build=yes
```


### Clean up build files
```
# Linux, other Unix, Git bash on Windows
scons --clean
rm project/addons/terrain_3d/bin/*
find . -iregex '.+\.\(a\|lib\|o\|obj\|os\)' -delete

# Windows
scons --clean
del /q project\addons\terrain_3d\bin\*.*
del /s /q *.a *.lib *.o *.obj *.os
```


### Manually specify the target platform
This plugin supports Windows, Linux and macOS. See [Platform Support](platforms.md) for the status of other platforms.

```
# platform: Target platform (linux|macos|windows|android|ios|javascript)

scons platform=linux
```


### Using C++20
The C++ standard used in Godot and Godot-cpp is C++17. However you may use C++20 for building GDExtensions if desired.

Our [SConstruct](https://github.com/TokisanGames/Terrain3D/blob/main/SConstruct#L57-L61) file has some commented code towards the bottom that will replace the standard.


### See all options
```
# Godot custom build options
scons --help

# Scons application options
scons -H
```


## Building as an Engine Module

Terrain3D is built as a GDExtension. It could be built into the engine as a custom module, with minor modification. This would allow for a single executable or for console platforms. See [issue #978](https://github.com/TokisanGames/Terrain3D/issues/978).

Some key changes have been made to make it easier to build Terrain3D as a module or a gdextension:
* All Godot includes are included via `src/godot_compat.h`, depending on if building for godot-cpp or as an engine module.
* Server singletons are reached through the macros `RS` (RenderingServer), `PS` (PhysicsServer), `RLDR` (ResourceLoader), and `RSVR` (ResourceSaver), defined in `src/constants.h`.

The internal engine API changes often, so building Terrain3D as a module requires pinning it to a specific API. Remaining items you need to do to build it include:
* Fill in the module block of `godot_compat.h` with the engine includes matching the godot-cpp includes above it. It already has a `UtilityFunctions` replacement for logging and the module definitions of `RLDR` and `RSVR`.
* Handle the places where the engine's C++ API differs from godot-cpp, such as rendering and physics enum scope, shader parameter lists, `intersect_ray()`, `take_over_path()`, and `FileAccess::file_exists()`. Use `#ifdef GODOT_MODULE` where needed.
* Add an engine module folder named `terrain_3d` with the source, and an `SCsub` and `config.py`.
* Build Godot with `custom_modules=<path to that folder's parent>`.

Notes:
* The module folder must be named `terrain_3d`. Godot derives the module's initialization function names from the folder name, and `register_types.cpp` defines `initialize_terrain_3d_module()` and `uninitialize_terrain_3d_module()`.
* Build both the editor and the export templates (`target=template_debug` and `target=template_release`) with the module. The official export templates do not include Terrain3D, so games exported with them will not have it.
* In your project, delete `addons/terrain_3d/terrain.gdextension` and `addons/terrain_3d/bin/`, otherwise Godot will try to register the Terrain3D classes twice. Keep the rest of `addons/terrain_3d`, which contains the editor plugin, icons, and extras.


## Troubleshooting

### Debugging the source code
In addition to the [debug logs](troubleshooting.md#debug-logs) dumped to the console, it is possible to debug Godot and Terrain3D, stepping through the full source code for both projects, viewing the callstack, and watching variables. We do it in MSVC regularly with these steps.

* Build Terrain3D with `scons dev_build=yes`.
* Build Godot with `scons debug_symbols=true`.
* Start Godot with the debugger from within the Godot source project, rather than the Terrain3D project.
* The debugger will attach to the Project Manager. After you load your project in the editor, or your game scene, `Debug/Attach to Process...` to reattach the debugger to the new process. Alternatively, adjust your debug startup command so Godot loads your project in the editor or runs your game scene directly and the debugger will attach to it on startup.
* Since you started in the Godot project, upon hitting a breakpoint in Terrain3D, it will ask for the location of the file. Once found, it should have no problem loading the source code.

If you have problems, use `Debug/Windows/Modules` to display the dependent libraries and ensure the symbols for Godot and Terrain3D are loaded.

You can also debug only Terrain3D, using the official Godot binary. You'll be able to view and step through Terrain3D code. Any calls to Godot will be processed, but you won't be able to step through the code or watch variables without the symbols.


### When running scons, I get these errors:

```
Terrain3D$ scons
scons: Reading SConscript files ...

scons: warning: Calling missing SConscript without error is deprecated.
Transition by adding must_exist=False to SConscript calls.
Missing SConscript 'godot-cpp\SConstruct'
File "C:\gd\Terrain3D\SConstruct", line 6, in <module>
AttributeError: 'NoneType' object has no attribute 'Append':
  File "C:\gd\Terrain3D\SConstruct", line 9:
    env.Append(CPPPATH=["src/"])

```

Your godot-cpp directory is probably empty. Review the instructions above for updating the submodule.


### I can build the plugin, however Godot instantly crashes. 
Your godot-cpp version probably does not match your engine version. See section 3 above to learn how to identify and change versions. Test the example project in the next question.


### How can I make sure godot-cpp is the right version and working?
You'll find a test project in `godot-cpp/test/`. Make sure this test project works with your Godot version first, then come back and try Terrain3D again.
  * Build the example plugin by typing `scons` while in the `godot-cpp/test/` directory.
  * Copy `example.gdextension` and `bin` into the root folder of your project.
  * Run Godot. If it crashes, you're on the wrong version, or Godot-cpp has a problem that the maintainers will need to resolve.
  * Create a new scene.
  * Add a new `Example` node. When clicking the node, you should see an `Example` section and `Property From List` and various `Dproperty#` variables in the inspector.
