// Generado por generar.mjs
#ifdef PASO
    case 0: { auto &x = g_plc.INST_G32; PASO(x); x.run(); if (fin) *fin = (x.X8 ? 1u : 0u); break; }
    case 1: { auto &x = g_plc.INST_G64; PASO(x); x.run(); if (fin) *fin = (x.X16 ? 1u : 0u); break; }
    case 2: { auto &x = g_plc.INST_G128; PASO(x); x.run(); if (fin) *fin = (x.X16 ? 1u : 0u) | (x.X32 ? 2u : 0u); break; }
    case 3: { auto &x = g_plc.INST_G256; PASO(x); x.run(); if (fin) *fin = (x.X16 ? 1u : 0u) | (x.X32 ? 2u : 0u) | (x.X48 ? 4u : 0u) | (x.X64 ? 8u : 0u); break; }
    case 4: { auto &x = g_plc.INST_G400; PASO(x); x.run(); if (fin) *fin = (x.X16 ? 1u : 0u) | (x.X32 ? 2u : 0u) | (x.X48 ? 4u : 0u) | (x.X64 ? 8u : 0u) | (x.X80 ? 16u : 0u) | (x.X96 ? 32u : 0u) | (x.X100 ? 64u : 0u); break; }
    case 5: { auto &x = g_plc.INST_G512; PASO(x); x.run(); if (fin) *fin = (x.X16 ? 1u : 0u) | (x.X32 ? 2u : 0u) | (x.X48 ? 4u : 0u) | (x.X64 ? 8u : 0u) | (x.X80 ? 16u : 0u) | (x.X96 ? 32u : 0u) | (x.X112 ? 64u : 0u) | (x.X128 ? 128u : 0u); break; }
    case 6: { auto &x = g_plc.INST_G800; PASO(x); x.run(); if (fin) *fin = (x.X16 ? 1u : 0u) | (x.X32 ? 2u : 0u) | (x.X48 ? 4u : 0u) | (x.X64 ? 8u : 0u) | (x.X80 ? 16u : 0u) | (x.X96 ? 32u : 0u) | (x.X112 ? 64u : 0u) | (x.X128 ? 128u : 0u) | (x.X144 ? 256u : 0u) | (x.X160 ? 512u : 0u) | (x.X176 ? 1024u : 0u) | (x.X192 ? 2048u : 0u) | (x.X200 ? 4096u : 0u); break; }
#else
    case 0: new (&g_plc.INST_G32) Program_G32(); break;
    case 1: new (&g_plc.INST_G64) Program_G64(); break;
    case 2: new (&g_plc.INST_G128) Program_G128(); break;
    case 3: new (&g_plc.INST_G256) Program_G256(); break;
    case 4: new (&g_plc.INST_G400) Program_G400(); break;
    case 5: new (&g_plc.INST_G512) Program_G512(); break;
    case 6: new (&g_plc.INST_G800) Program_G800(); break;
#endif
