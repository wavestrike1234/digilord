{
 "patcher": {
  "fileversion": 1,
  "appversion": {
   "major": 9,
   "minor": 0,
   "revision": 7,
   "architecture": "x64",
   "modernui": 1
  },
  "classnamespace": "box",
  "rect": [
   100,
   100,
   640,
   600
  ],
  "default_fontsize": 10.0,
  "default_fontname": "Arial Bold",
  "gridsize": [
   8.0,
   8.0
  ],
  "boxes": [
   {
    "box": {
     "id": "v-in1",
     "maxclass": "newobj",
     "numinlets": 0,
     "numoutlets": 1,
     "patching_rect": [
      20,
      20,
      40,
      22
     ],
     "text": "in 1",
     "outlettype": [
      ""
     ]
    }
   },
   {
    "box": {
     "id": "v-in2",
     "maxclass": "newobj",
     "numinlets": 0,
     "numoutlets": 1,
     "patching_rect": [
      300,
      20,
      40,
      22
     ],
     "text": "in 2",
     "outlettype": [
      ""
     ]
    }
   },
   {
    "box": {
     "id": "v-in3",
     "maxclass": "newobj",
     "numinlets": 0,
     "numoutlets": 1,
     "patching_rect": [
      420,
      20,
      50,
      22
     ],
     "text": "in~ 3",
     "outlettype": [
      "signal"
     ]
    }
   },
   {
    "box": {
     "id": "v-t",
     "maxclass": "newobj",
     "numinlets": 1,
     "numoutlets": 2,
     "patching_rect": [
      20,
      60,
      50,
      22
     ],
     "text": "t l l",
     "outlettype": [
      "",
      ""
     ]
    }
   },
   {
    "box": {
     "id": "v-up1",
     "maxclass": "newobj",
     "numinlets": 1,
     "numoutlets": 2,
     "patching_rect": [
      120,
      100,
      70,
      22
     ],
     "text": "unpack 0 0",
     "outlettype": [
      "int",
      "int"
     ]
    }
   },
   {
    "box": {
     "id": "v-pp",
     "maxclass": "newobj",
     "numinlets": 1,
     "numoutlets": 1,
     "patching_rect": [
      120,
      140,
      80,
      22
     ],
     "text": "prepend pit",
     "outlettype": [
      ""
     ]
    }
   },
   {
    "box": {
     "id": "v-up2",
     "maxclass": "newobj",
     "numinlets": 1,
     "numoutlets": 2,
     "patching_rect": [
      20,
      100,
      70,
      22
     ],
     "text": "unpack 0 0",
     "outlettype": [
      "int",
      "int"
     ]
    }
   },
   {
    "box": {
     "id": "v-sel",
     "maxclass": "newobj",
     "numinlets": 2,
     "numoutlets": 2,
     "patching_rect": [
      20,
      140,
      50,
      22
     ],
     "text": "sel 0",
     "outlettype": [
      "bang",
      ""
     ]
    }
   },
   {
    "box": {
     "id": "v-goff",
     "maxclass": "message",
     "numinlets": 2,
     "numoutlets": 1,
     "patching_rect": [
      20,
      180,
      60,
      22
     ],
     "text": "ngate 0",
     "outlettype": [
      ""
     ]
    }
   },
   {
    "box": {
     "id": "v-tbb",
     "maxclass": "newobj",
     "numinlets": 1,
     "numoutlets": 2,
     "patching_rect": [
      100,
      180,
      50,
      22
     ],
     "text": "t b b",
     "outlettype": [
      "bang",
      "bang"
     ]
    }
   },
   {
    "box": {
     "id": "v-gon",
     "maxclass": "message",
     "numinlets": 2,
     "numoutlets": 1,
     "patching_rect": [
      180,
      220,
      60,
      22
     ],
     "text": "ngate 1",
     "outlettype": [
      ""
     ]
    }
   },
   {
    "box": {
     "id": "v-busy",
     "maxclass": "message",
     "numinlets": 2,
     "numoutlets": 1,
     "patching_rect": [
      260,
      220,
      30,
      22
     ],
     "text": "1",
     "outlettype": [
      ""
     ]
    }
   },
   {
    "box": {
     "id": "v-f",
     "maxclass": "newobj",
     "numinlets": 2,
     "numoutlets": 1,
     "patching_rect": [
      100,
      220,
      30,
      22
     ],
     "text": "f",
     "outlettype": [
      "float"
     ]
    }
   },
   {
    "box": {
     "id": "v-add",
     "maxclass": "newobj",
     "numinlets": 2,
     "numoutlets": 1,
     "patching_rect": [
      140,
      260,
      40,
      22
     ],
     "text": "+ 1",
     "outlettype": [
      "int"
     ]
    }
   },
   {
    "box": {
     "id": "v-pn",
     "maxclass": "newobj",
     "numinlets": 1,
     "numoutlets": 1,
     "patching_rect": [
      100,
      300,
      90,
      22
     ],
     "text": "prepend ntrig",
     "outlettype": [
      ""
     ]
    }
   },
   {
    "box": {
     "id": "v-edge",
     "maxclass": "newobj",
     "numinlets": 1,
     "numoutlets": 2,
     "patching_rect": [
      420,
      460,
      50,
      22
     ],
     "text": "edge~",
     "outlettype": [
      "bang",
      "bang"
     ]
    }
   },
   {
    "box": {
     "id": "v-free",
     "maxclass": "message",
     "numinlets": 2,
     "numoutlets": 1,
     "patching_rect": [
      460,
      500,
      30,
      22
     ],
     "text": "0",
     "outlettype": [
      ""
     ]
    }
   },
   {
    "box": {
     "id": "v-tp",
     "maxclass": "newobj",
     "numinlets": 1,
     "numoutlets": 2,
     "patching_rect": [
      300,
      540,
      70,
      22
     ],
     "text": "thispoly~",
     "outlettype": [
      "",
      ""
     ]
    }
   },
   {
    "box": {
     "id": "v-out",
     "maxclass": "newobj",
     "numinlets": 1,
     "numoutlets": 0,
     "patching_rect": [
      300,
      460,
      50,
      22
     ],
     "text": "out~ 1"
    }
   },
   {
    "box": {
     "id": "v-gen",
     "maxclass": "newobj",
     "text": "gen~",
     "numinlets": 1,
     "numoutlets": 3,
     "outlettype": [
      "signal",
      "signal",
      "signal"
     ],
     "patching_rect": [
      300,
      380,
      140,
      22
     ],
     "patcher": {
      "fileversion": 1,
      "appversion": {
       "major": 9,
       "minor": 0,
       "revision": 7,
       "architecture": "x64",
       "modernui": 1
      },
      "classnamespace": "dsp.gen",
      "rect": [
       100,
       100,
       760,
       680
      ],
      "boxes": [
       {
        "box": {
         "id": "cb",
         "maxclass": "codebox",
         "code": "// ===== JUNO-style voice (one of six, runs inside poly~) =====\n// in1: shared LFO (triangle, -1..1)   out1: audio   out2: 1 while the voice is sounding\nblep(t, dt) {\n\tr = 0;\n\tif (t < dt) {\n\t\tx = t / dt;\n\t\tr = x + x - x * x - 1;\n\t} else if (t > 1 - dt) {\n\t\tx = (t - 1) / dt;\n\t\tr = x * x + x + x + 1;\n\t}\n\treturn r;\n}\n\nParam pit(60);\nParam ngate(0, min=0, max=1);\nParam ntrig(0);\nParam dcorange(1, min=0, max=2);       // 0 = 16', 1 = 8', 2 = 4'\nParam lfodel(0, min=0, max=1);      // LFO DELAY TIME 0..3 s\nParam lfodco(0, min=0, max=1);      // DCO LFO (vibrato depth)\nParam pwm(0.5, min=0, max=1);\nParam pwmmode(0, min=0, max=1);     // 0 = LFO, 1 = MAN\nParam pulseon(0, min=0, max=1);\nParam sawon(1, min=0, max=1);\nParam sublvl(0.4, min=0, max=1);\nParam noiselvl(0, min=0, max=1);\nParam vcffreq(0.55, min=0, max=1);\nParam vcfres(0.15, min=0, max=1);\nParam envpol(0, min=0, max=1);      // 0 = normal, 1 = inverted\nParam vcfenv(0.35, min=0, max=1);\nParam vcflfo(0, min=0, max=1);\nParam vcfkey(0.6, min=0, max=1);\nParam vcamode(0, min=0, max=1);     // 0 = ENV, 1 = GATE\nParam vcalevel(0.5, min=0, max=1);\nParam atk(0.1, min=0, max=1);\nParam dec(0.45, min=0, max=1);\nParam sus(0.6, min=0, max=1);\nParam rel(0.4, min=0, max=1);\nParam porta(0, min=0, max=1);\nParam portaon(0, min=0, max=1);\nParam analog(0.3, min=0, max=1);\nParam pano(0, min=0, max=10);   // PANO spread\nParam vidx(1);                  // this voice (thispoly~)\n\nHistory lastnt(0);\nHistory stg(0);\nHistory envv(0);\nHistory gsm(0);\nHistory dly(0);\nHistory freq(261.6);\nHistory ph(0);\nHistory subph(0);\nHistory detune(0);\nHistory drift(0);\nHistory driftt(0);\nHistory z1(0);\nHistory z2(0);\nHistory z3(0);\nHistory z4(0);\nHistory fcs(1000);\n\nlfo = in1;\n\n// ---- note on / off ----\nif (ntrig != lastnt) {\n\tlastnt = ntrig;\n\tstg = 1;\n\tdly = 0;\n\tdetune = analog * noise() * 110;            // ANALOG dial: per-note detune (cents), same scale as the bass\n}\nif (ngate < 0.5) {\n\tif (stg == 1 || stg == 2) {\n\t\tstg = 4;\n\t}\n}\n\n// ---- pitch: dcorange, portamento, analog drift, delayed LFO vibrato ----\nif (noise() > 0.9993) {\n\tdriftt = noise();\n}\ndrift = drift + (driftt - drift) * 0.00002;\ntarget = mtof(pit) * pow(2, dcorange - 1) * pow(2, (detune + analog * drift * 45) / 1200);\ngc = 1;\nif (portaon > 0.5) {\n\tgc = 1 - exp(0 - 1 / max(porta * porta * 1.5 * samplerate + 1, 1));\n}\nfreq = freq + (target - freq) * gc;\ndly = min(1, dly + 1 / max(lfodel * 3 * samplerate, 1));\nlfoa = lfo * dly;\nf = freq * pow(2, lfoa * lfodco * lfodco * 0.5);\n\n// ---- DCO: saw, pulse (derived from the same ramp), square sub one octave down, noise ----\ndt = min(f / samplerate, 0.45);\nph = wrap(ph + dt, 0, 1);\nsubph = wrap(subph + dt * 0.5, 0, 1);\nsaw = 2 * ph - 1 - blep(ph, dt);\npw = 0.5 - pwm * 0.45;\nif (pwmmode < 0.5) {\n\tpw = 0.5 - pwm * 0.45 * (lfo * 0.5 + 0.5);\n}\npls = (ph < pw) * 2 - 1;\npls = pls + blep(ph, dt) - blep(wrap(ph - pw + 1, 0, 1), dt);\nsb = (subph < 0.5) * 2 - 1;\nsb = sb + blep(subph, dt * 0.5) - blep(wrap(subph + 0.5, 0, 1), dt * 0.5);\nosc = (saw * sawon + pls * pulseon + sb * sublvl + noise() * noiselvl) * 0.42;\n\n// ---- ENV (one ADSR for VCF and VCA): A 1.5 ms..3 s, D/R 1.5 ms..12 s ----\ntA = 0.0015 * pow(2000, atk);\ntD = 0.0015 * pow(8000, dec);\ntR = 0.0015 * pow(8000, rel);\nif (stg == 1) {\n\tenvv = envv + (1.25 - envv) * (1 - exp(0 - 1.609 / max(tA * samplerate, 1)));\n\tif (envv >= 1) {\n\t\tenvv = 1;\n\t\tstg = 2;\n\t}\n} else if (stg == 2) {\n\tenvv = envv + (sus - envv) * (1 - exp(0 - 4 / max(tD * samplerate, 1)));\n} else if (stg == 4) {\n\tenvv = envv * exp(0 - 4 / max(tR * samplerate, 1));\n\tif (envv < 0.0001) {\n\t\tenvv = 0;\n\t\tstg = 0;\n\t}\n}\ngsm = gsm + ((ngate > 0.5) - gsm) * (1 - exp(0 - 1 / (0.002 * samplerate)));\n\n// ---- VCF: 24 dB/oct ladder (zero-delay feedback), FREQ, RES, ENV (+/-), LFO, KYBD ----\npol = 1 - 2 * (envpol > 0.5);\noct = vcffreq * 10 + (pit + (dcorange - 1) * 12 - 60) / 12 * vcfkey + pol * vcfenv * 9 * envv + vcflfo * 4 * lfoa;\nfc = clamp(20 * pow(2, oct), 20, min(samplerate * 0.45, 20000));\nfcs = fcs + (fc - fcs) * (1 - exp(0 - 1 / (0.0003 * samplerate)));\ng = tan(pi * fcs / samplerate);\nG = g / (1 + g);\nk = vcfres * 4.1;\nG2 = G * G;\nG4 = G2 * G2;\nsg = G2 * G * (1 - G) * z1 + G2 * (1 - G) * z2 + G * (1 - G) * z3 + (1 - G) * z4;\ny4e = (G4 * osc + sg) / (1 + k * G4);\nu = tanh((osc - k * y4e) * 1.2);\nv1 = (u - z1) * G;\ny1 = v1 + z1;\nz1 = y1 + v1;\nv2 = (y1 - z2) * G;\ny2 = v2 + z2;\nz2 = y2 + v2;\nv3 = (y2 - z3) * G;\ny3 = v3 + z3;\nz3 = y3 + v3;\nv4 = (y3 - z4) * G;\ny4 = v4 + z4;\nz4 = y4 + v4;\nif (isnan(z1 + z2 + z3 + z4) || abs(z4) > 50) {\n\tz1 = 0;\n\tz2 = 0;\n\tz3 = 0;\n\tz4 = 0;\n\ty4 = 0;\n}\n\n// ---- VCA: ENV or GATE, LEVEL ----\namp = envv;\nif (vcamode > 0.5) {\n\tamp = gsm;\n}\nvsig = y4 * (1 + k * 0.3) * amp * vcalevel * 2 * 0.5;\n// PANO: each voice its own place, alternating sides so a chord spreads out\nvpos = selector(clamp(floor(vidx + 0.5), 1, 6), -1, 1, -0.6, 0.6, -0.2, 0.2);\nvpan = vpos * pano * 0.1;\nout1 = vsig * cos((vpan + 1) * pi * 0.25) * sqrt(2);\nout3 = vsig * sin((vpan + 1) * pi * 0.25) * sqrt(2);\nout2 = (stg > 0) || (gsm > 0.0005);\n",
         "fontface": 0,
         "fontname": "<Monospaced>",
         "fontsize": 12.0,
         "numinlets": 1,
         "numoutlets": 3,
         "outlettype": [
          "",
          "",
          ""
         ],
         "patching_rect": [
          20,
          60,
          700,
          500
         ]
        }
       },
       {
        "box": {
         "id": "in1",
         "maxclass": "newobj",
         "text": "in 1",
         "numinlets": 0,
         "numoutlets": 1,
         "outlettype": [
          ""
         ],
         "patching_rect": [
          20,
          20,
          40,
          22
         ]
        }
       },
       {
        "box": {
         "id": "out1",
         "maxclass": "newobj",
         "text": "out 1",
         "numinlets": 1,
         "numoutlets": 0,
         "patching_rect": [
          20,
          600,
          40,
          22
         ]
        }
       },
       {
        "box": {
         "id": "out2",
         "maxclass": "newobj",
         "text": "out 2",
         "numinlets": 1,
         "numoutlets": 0,
         "patching_rect": [
          80,
          600,
          40,
          22
         ]
        }
       },
       {
        "box": {
         "id": "out3",
         "maxclass": "newobj",
         "text": "out 3",
         "numinlets": 1,
         "numoutlets": 0,
         "patching_rect": [
          140,
          600,
          40,
          22
         ]
        }
       }
      ],
      "lines": [
       {
        "patchline": {
         "source": [
          "in1",
          0
         ],
         "destination": [
          "cb",
          0
         ]
        }
       },
       {
        "patchline": {
         "source": [
          "cb",
          0
         ],
         "destination": [
          "out1",
          0
         ]
        }
       },
       {
        "patchline": {
         "source": [
          "cb",
          1
         ],
         "destination": [
          "out2",
          0
         ]
        }
       },
       {
        "patchline": {
         "source": [
          "cb",
          2
         ],
         "destination": [
          "out3",
          0
         ]
        }
       }
      ]
     }
    }
   },
   {
    "box": {
     "id": "v-out2",
     "maxclass": "newobj",
     "text": "out~ 2",
     "numinlets": 1,
     "numoutlets": 0,
     "patching_rect": [
      360,
      460,
      50,
      22
     ]
    }
   },
   {
    "box": {
     "id": "v-lb",
     "maxclass": "newobj",
     "text": "loadbang",
     "numinlets": 1,
     "numoutlets": 1,
     "outlettype": [
      "bang"
     ],
     "patching_rect": [
      380,
      500,
      60,
      22
     ]
    }
   },
   {
    "box": {
     "id": "v-tp2",
     "maxclass": "newobj",
     "text": "thispoly~",
     "numinlets": 1,
     "numoutlets": 2,
     "outlettype": [
      "int",
      "int"
     ],
     "patching_rect": [
      380,
      540,
      70,
      22
     ]
    }
   },
   {
    "box": {
     "id": "v-vix",
     "maxclass": "newobj",
     "text": "prepend vidx",
     "numinlets": 1,
     "numoutlets": 1,
     "outlettype": [
      ""
     ],
     "patching_rect": [
      380,
      580,
      80,
      22
     ]
    }
   }
  ],
  "lines": [
   {
    "patchline": {
     "source": [
      "v-in1",
      0
     ],
     "destination": [
      "v-t",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-t",
      1
     ],
     "destination": [
      "v-up1",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-up1",
      0
     ],
     "destination": [
      "v-pp",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-pp",
      0
     ],
     "destination": [
      "v-gen",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-t",
      0
     ],
     "destination": [
      "v-up2",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-up2",
      1
     ],
     "destination": [
      "v-sel",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-sel",
      0
     ],
     "destination": [
      "v-goff",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-goff",
      0
     ],
     "destination": [
      "v-gen",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-sel",
      1
     ],
     "destination": [
      "v-tbb",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-tbb",
      1
     ],
     "destination": [
      "v-gon",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-gon",
      0
     ],
     "destination": [
      "v-gen",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-tbb",
      1
     ],
     "destination": [
      "v-busy",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-busy",
      0
     ],
     "destination": [
      "v-tp",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-tbb",
      0
     ],
     "destination": [
      "v-f",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-f",
      0
     ],
     "destination": [
      "v-add",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-add",
      0
     ],
     "destination": [
      "v-f",
      1
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-f",
      0
     ],
     "destination": [
      "v-pn",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-pn",
      0
     ],
     "destination": [
      "v-gen",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-in2",
      0
     ],
     "destination": [
      "v-gen",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-in3",
      0
     ],
     "destination": [
      "v-gen",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-gen",
      0
     ],
     "destination": [
      "v-out",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-gen",
      1
     ],
     "destination": [
      "v-edge",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-edge",
      1
     ],
     "destination": [
      "v-free",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-free",
      0
     ],
     "destination": [
      "v-tp",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-gen",
      2
     ],
     "destination": [
      "v-out2",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-lb",
      0
     ],
     "destination": [
      "v-tp2",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-tp2",
      0
     ],
     "destination": [
      "v-vix",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-vix",
      0
     ],
     "destination": [
      "v-gen",
      0
     ]
    }
   }
  ],
  "autosave": 0
 }
}