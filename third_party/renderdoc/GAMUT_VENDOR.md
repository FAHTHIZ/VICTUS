# renderdoc_app.h

RenderDoc's in-application API header, copied unmodified from
https://github.com/baldurk/renderdoc/blob/v1.x/renderdoc/api/app/renderdoc_app.h
(MIT, Copyright (c) 2015-2026 Baldur Karlsson; the licence is at the top of the file).

Only this header is vendored. RenderDoc itself is never linked or shipped: Studio looks for a
copy that the user installed (or that launched Studio) at run time (ADR-0979,
`engine/platform/src/gpu_capture.cpp`).
