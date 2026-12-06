# Third-Party Notices & License Compliance

This software includes third-party open-source libraries and components. Below is the list of third-party software packages used in this MVP release, along with their respective licensing terms:

---

## 1. xBIM Toolkit (xBIM.Ifc, xBIM.Common, xBIM.Ifc4, xBIM.Ifc2x3)
- **License**: CDDL 1.0 (Common Development and Distribution License)
- **Usage**: Used in `backend/src/Infrastructure/Ifc4BimAdapter.cs` for IFC4 building information model parsing, entity extraction, and structured object mapping.
- **Compliance Statement**:
  - The xBIM Toolkit binaries are consumed via official NuGet package references without any source code modification.
  - Per CDDL 1.0 requirements, xBIM remains separate as a dynamically linked dependency. No xBIM source code has been altered or directly embedded.

---

## 2. nlohmann/json
- **License**: MIT License
- **Usage**: Vendored as a single header at `core/third_party/nlohmann/json.hpp`
  (v3.11.3, SHA-256 9bea4c8066ef4a1c206b2be5a36302f8926f7fdc6087af5d20b417d0cf103ea6).
  It is the JSON parser for the C ABI pipeline (`core/src/c_api.cpp`) and the rule
  engine (`core/src/rule_engine.cpp`), replacing the previous hand-rolled parser.
- **Compliance**: The full MIT text is retained at `core/third_party/nlohmann/LICENSE.MIT`.

---

## 3. Three.js
- **License**: MIT License
- **Usage**: Used in `web/src/App.tsx` for 3D WebGL rendering of pipe networks, sprinkler heads, and pressure heatmap visual overlays.

---

## 4. Vazirmatn Font
- **License**: SIL Open Font License 1.1 (OFL-1.1)
- **Usage**: Used in `web/index.html` and `web/src/App.tsx` for Persian typography and RTL UI layout rendering.

---

## 5. xUnit & Microsoft.NET.Test.Sdk
- **License**: Apache License 2.0 / MIT License
- **Usage**: Used in `backend/tests/BackendTests` for automated unit and integration testing.

---

## 6. React & Vite
- **License**: MIT License
- **Usage**: Used in `web/` for frontend single-page application framework and build bundling.
