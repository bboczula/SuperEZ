# SuperEZ 1.8
 A super-easy DirectX12 game engine.

## Demo

https://github.com/user-attachments/assets/4bb6d7aa-6908-4506-8723-eba0abe64d08

## Release Notes
- Screen Space Ambient Occlusion
  - Added a Normals and Depth prepass, the Forward Pass reuses its depth
  - Ambient Occlusion is calculated in a compute shader, blurred, and applied to the ambient light
  - Radius, bias and intensity can be changed in the settings, there is also a debug view that shows only the AO
  - Enabled by default
- Linear Color Pipeline
  - Lighting is now calculated in linear space, and converted to sRGB in the Composition Pass
  - MIP Levels are generated in linear space too
  - Can be switched off for comparison
- Asset Library and Scene Saving
  - Meshes from the scene's library can be searched, textured and added to the scene from the Editor
  - Objects can be duplicated (Ctrl+D) and their transforms can be edited
  - Scenes can be saved back to XML (Save and Save As)
- Camera Move
  - Moves the camera smoothly from point A to point B, which is useful for recording footage
  - It is set up in the Editor, and played with F9 in every build
- Simple Font Rendering
  - Added a User Interface pass that draws text with a bitmap font
  - For now it only shows the engine version in the corner
- Much Faster Scene Loading
  - Switched to AssetSuite 2.0, with a multithreaded OBJ decoder
  - Geometry now lives in the GPU memory, which makes big scenes render faster
  - San Miguel (10M triangles) now loads in about 9 s instead of 62 s in the Editor
- Profiling and Debugging
  - Added Tracy profiler support to the Editor build
  - FPS and frame time are now visible in the Editor status bar and in the game window title
  - D3D12 debug layer is now off by default, use `--d3d-debug` or `--gpu-validation` to enable it
- Brand new Memory game as a demo
  - Find all the matching pairs

## Build
This repository uses the submodules, therefore you need to remember to clone them too.
```
git clone --recurse-submodules <your-repo-url>
```

If you already cloned wihout submodules, you need to do this.
```
git submodule init
git submodule update
```

The executables load scenes from an `assets` folder in the directory they run from, so copy the `assets` folder from the repository to `bin/Debug`, `bin/Release` and `bin/Final`. Do this before building Editor, because the Editor build copies its assets from `bin/Debug/assets`.

## Documentation

- [Handling Geometry](docs/handling-geometry.md)
- [Handling Textures](docs/handling-textures.md)
- [Functional Specification](docs/functional-specification/README.md)
- [Asset Import Pipeline](docs/asset-import-pipeline.md)

## Credits

The Sponza scene is based on the model by Marko Dabrovic (2002). It is not covered by this repository's MIT license.
