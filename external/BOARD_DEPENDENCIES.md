# Board editor dependencies

Vendored upstream source subsets, with unmodified license files:

- Dear ImGui **v1.91.9b**, https://github.com/ocornut/imgui/tree/v1.91.9b
  (core, official SDL3 / SDL_Renderer3 backends, std::string helpers).
  License: `imgui/LICENSE.txt`.
- nlohmann/json **v3.12.0**, https://github.com/nlohmann/json/tree/v3.12.0
  (single header). License: `json/LICENSE.MIT`.

Normal CMake configuration/build does not download dependencies.
