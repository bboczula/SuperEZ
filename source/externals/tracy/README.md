# Tracy client

Client part (`public/`) of the Tracy profiler v0.15.1, from
https://github.com/wolfpld/tracy at tag `v0.15.1`. Only `public/` is
vendored; the profiler UI is a separate download.

Tracy is enabled only in the Editor configuration (`TRACY_ENABLE` in
premake5.lua). In the other configurations the `ZoneScoped` and `FrameMark`
macros compile to nothing. Connect with Tracy Profiler 0.15.1; the client and
the profiler must use the same protocol version.
