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
     "text": "in 1",
     "numinlets": 0,
     "numoutlets": 1,
     "patching_rect": [
      20,
      20,
      40,
      22
     ],
     "outlettype": [
      ""
     ]
    }
   },
   {
    "box": {
     "id": "v-in2",
     "maxclass": "newobj",
     "text": "in 2",
     "numinlets": 0,
     "numoutlets": 1,
     "patching_rect": [
      300,
      20,
      40,
      22
     ],
     "outlettype": [
      ""
     ]
    }
   },
   {
    "box": {
     "id": "v-t",
     "maxclass": "newobj",
     "text": "t b l",
     "numinlets": 1,
     "numoutlets": 2,
     "patching_rect": [
      20,
      60,
      50,
      22
     ],
     "outlettype": [
      "bang",
      ""
     ]
    }
   },
   {
    "box": {
     "id": "v-up",
     "maxclass": "newobj",
     "text": "unpack 0. 0. 0.",
     "numinlets": 1,
     "numoutlets": 3,
     "patching_rect": [
      120,
      100,
      100,
      22
     ],
     "outlettype": [
      "float",
      "float",
      "float"
     ]
    }
   },
   {
    "box": {
     "id": "v-pp",
     "maxclass": "newobj",
     "text": "prepend p2_mpit",
     "numinlets": 1,
     "numoutlets": 1,
     "patching_rect": [
      120,
      140,
      100,
      22
     ],
     "outlettype": [
      ""
     ]
    }
   },
   {
    "box": {
     "id": "v-pv",
     "maxclass": "newobj",
     "text": "prepend p2_mvel",
     "numinlets": 1,
     "numoutlets": 1,
     "patching_rect": [
      230,
      140,
      100,
      22
     ],
     "outlettype": [
      ""
     ]
    }
   },
   {
    "box": {
     "id": "v-pg",
     "maxclass": "newobj",
     "text": "prepend p2_mglen",
     "numinlets": 1,
     "numoutlets": 1,
     "patching_rect": [
      340,
      140,
      100,
      22
     ],
     "outlettype": [
      ""
     ]
    }
   },
   {
    "box": {
     "id": "v-tb",
     "maxclass": "newobj",
     "text": "t b b b",
     "numinlets": 1,
     "numoutlets": 3,
     "patching_rect": [
      20,
      100,
      60,
      22
     ],
     "outlettype": [
      "bang",
      "bang",
      "bang"
     ]
    }
   },
   {
    "box": {
     "id": "v-on",
     "maxclass": "message",
     "text": "mute 0, 1",
     "numinlets": 2,
     "numoutlets": 1,
     "patching_rect": [
      20,
      220,
      70,
      22
     ],
     "outlettype": [
      ""
     ]
    }
   },
   {
    "box": {
     "id": "v-f",
     "maxclass": "newobj",
     "text": "f",
     "numinlets": 2,
     "numoutlets": 1,
     "patching_rect": [
      100,
      220,
      30,
      22
     ],
     "outlettype": [
      "float"
     ]
    }
   },
   {
    "box": {
     "id": "v-add",
     "maxclass": "newobj",
     "text": "+ 1",
     "numinlets": 2,
     "numoutlets": 1,
     "patching_rect": [
      100,
      250,
      40,
      22
     ],
     "outlettype": [
      "int"
     ]
    }
   },
   {
    "box": {
     "id": "v-pn",
     "maxclass": "newobj",
     "text": "prepend p2_ntrig",
     "numinlets": 1,
     "numoutlets": 1,
     "patching_rect": [
      100,
      290,
      100,
      22
     ],
     "outlettype": [
      ""
     ]
    }
   },
   {
    "box": {
     "id": "v-edge",
     "maxclass": "newobj",
     "text": "edge~",
     "numinlets": 1,
     "numoutlets": 2,
     "patching_rect": [
      460,
      440,
      50,
      22
     ],
     "outlettype": [
      "bang",
      "bang"
     ]
    }
   },
   {
    "box": {
     "id": "v-off",
     "maxclass": "message",
     "text": "0, mute 1",
     "numinlets": 2,
     "numoutlets": 1,
     "patching_rect": [
      500,
      480,
      70,
      22
     ],
     "outlettype": [
      ""
     ]
    }
   },
   {
    "box": {
     "id": "v-tp",
     "maxclass": "newobj",
     "text": "thispoly~",
     "numinlets": 1,
     "numoutlets": 2,
     "patching_rect": [
      300,
      540,
      70,
      22
     ],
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
     "text": "out~ 1",
     "numinlets": 1,
     "numoutlets": 0,
     "patching_rect": [
      300,
      460,
      50,
      22
     ]
    }
   },
   {
    "box": {
     "id": "v-gen",
     "maxclass": "newobj",
     "text": "gen~",
     "numinlets": 1,
     "numoutlets": 2,
     "outlettype": [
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
         "code": "Param p2_mpit(60, min=0, max=127);\nParam p2_mglen(100, min=1, max=4000);\nParam p2_mhold(0, min=0, max=1);\nParam p2_mvel(100, min=0, max=127);\nParam p2_mrange(1, min=0, max=3);\nParam p2_msaw(0.85, min=0, max=1);\nParam p2_mpul(0.5, min=0, max=1);\nParam p2_msublvl(0.6, min=0, max=1);\nParam p2_mnoise(0, min=0, max=1);\nParam p2_mpw(0.5, min=0.04, max=0.96);\nParam p2_mpwm(0.3, min=0, max=1);\nParam p2_mpwmsrc(1, min=0, max=2);\nParam p2_msubtype(0, min=0, max=2);\nParam p2_mcut(2200, min=30, max=16000);\nParam p2_mres(0.3, min=0, max=1);\nParam p2_menv(0.6, min=-1, max=1);\nParam p2_mkey(0.3, min=0, max=1);\nParam p2_matt(0.05, min=0, max=1);\nParam p2_mdec(0.35, min=0, max=1);\nParam p2_msus(0.35, min=0, max=1);\nParam p2_mrel(0.18, min=0, max=1);\nParam p2_mlforate(5, min=0, max=30);\nParam p2_lfotrig(0, min=0, max=1);\nParam p2_lfosync(0, min=0, max=1);\nHistory p2_lfobl(-1);\nHistory p2_lfoeff(5);\nParam tempo(120, min=20, max=999);\nParam lfobar(0);\nParam p2_mlfovco(0, min=0, max=1);\nParam p2_mlfovcf(0, min=0, max=1);\nParam p2_mvca(0, min=0, max=1);\nParam p2_menvtrg(0, min=0, max=2);\nParam p2_mlfowave(0, min=0, max=3);\nParam p2_mlevel(0, min=-70, max=6);\nParam p2_mgli(0.0, min=0, max=0.5);\nParam p2_mvol(0.5, min=0, max=1);\nParam p2_mpan(0.2, min=-1, max=1);\nParam p2_mrev(0.0, min=0, max=1);\nParam p2_mdly(0.0, min=0, max=1);\nParam p2_mmu(0, min=0, max=1);\nParam p2_mso(0, min=0, max=1);\nHistory p2_mgt(0);\nHistory p2_mph(0);\nHistory p2_my1(0);\nHistory p2_my2(0);\nHistory p2_my3(0);\nHistory p2_my4(0);\nHistory p2_mstg(0);\nHistory p2_mtrg(261.6);\nHistory p2_mlg(0);\nHistory p2_mfreq(261.6);\nHistory p2_menvv(0);\nHistory p2_mlfoph(0);\nHistory p2_mgsm(0);\nHistory p2_mecap(0);\nHistory p2_mmet(0);\nHistory p2_mfcs(1000);\nHistory p2_mancent(0);\nHistory p2_mlfosh(0);\nHistory p2_mlfon(0);\nHistory p2_msubcnt(0);\nHistory p2_mz1(0);\nHistory p2_mz2(0);\nHistory p2_mz3(0);\nHistory p2_mz4(0);\nParam p2_ntrig(0);\nHistory p2_lastnt(0);\nParam analog(0.3, min=0, max=1);\nHistory anw(0);\nHistory anwt(0);\n// shared ANALOG drift, as in the main engine\nif (noise() > 0.9993) {\n\tanwt = noise();\n}\nanw = anw + (anwt - anw) * 0.00002;\nancents = analog * anw * 45;\n// ================= MELODY 2: second SH-101 voice (own sequence, triggered by p2_ntrig) =================\np2_trg = p2_ntrig != p2_lastnt;\np2_lastnt = p2_ntrig;\n// one oscillator core: saw, pulse (PWM) and the sub are all derived from the SAME phase, so the\n// sub is a phase-locked sub-harmonic that always starts at the same spot (the SH-101's signature).\n// range: 0=16' 1=8' 2=4' 3=2'; plus analog drift; attack on trigger\nif (p2_trg > 0) {\n\tp2_mgt = p2_mglen * samplerate * 0.001;\n\tp2_mtrg = mtof(p2_mpit) * pow(2, p2_mrange - 1);\n\tp2_mancent = analog * noise() * 110;\n\tp2_mtrg = p2_mtrg * pow(2, p2_mancent / 1200);\n\tif (p2_menvtrg < 0.5 || p2_menvtrg > 1.5 || p2_mlg < 0.5) {\n\t\tp2_mstg = 1;\n\t}\n}\np2_mgt = p2_mgt - 1;\np2_mgate = p2_mgt > 0 || p2_mhold > 0.5;\nif (p2_mgate < 0.5) {\n\tif (p2_mlg > 0.5) {\n\t\tp2_mstg = 4;\n\t}\n}\np2_mlg = p2_mgate;\n// glide\np2_mgc = 1 - exp(0 - 1 / max(p2_mgli * p2_mgli * samplerate * 4 + 1, 1));\np2_mfreq = p2_mfreq + (p2_mtrg - p2_mfreq) * p2_mgc;\n// LFO (triangle) -> vibrato + PWM\np2_lfoeff = p2_mlforate;\nif (p2_lfosync > 0.5) {\n\tp2_lfobt = pow(2, clamp(floor(log(tempo / 60 / max(p2_mlforate, 0.0001)) / log(2) + 0.5), -3, 5));\n\tp2_lfoeff = (p2_mlforate > 0.0001) * tempo / 60 / p2_lfobt;\n\tif (lfobar != p2_lfobl && p2_mlforate > 0.0001) {\n\t\tp2_mlfoph = wrap(lfobar * 4 / p2_lfobt, 0, 1);\n\t}\n}\np2_lfobl = lfobar;\nif (p2_trg > 0 && p2_lfotrig > 0.5) {\n\tp2_mlfoph = 0;\n\tp2_mlfosh = noise();\n}\np2_mlfoph = wrap(p2_mlfoph + p2_lfoeff / samplerate, 0, 1);\np2_mlfotri = abs(p2_mlfoph * 4 - 2) - 1;\nif (p2_mlfoph < p2_lfoeff / samplerate) {\n\tp2_mlfosh = noise();\n}\np2_mlfon = p2_mlfon + (noise() - p2_mlfon) * 0.25;\np2_mlfotri = p2_mlfotri * (p2_mlfowave < 0.5) + ((p2_mlfoph < 0.5) * 2 - 1) * (p2_mlfowave >= 0.5) * (p2_mlfowave < 1.5) + p2_mlfosh * (p2_mlfowave >= 1.5) * (p2_mlfowave < 2.5) + clamp(p2_mlfon * 3, -1, 1) * (p2_mlfowave >= 2.5);\nif (p2_menvtrg > 1.5 && p2_mgate > 0.5 && p2_mlfoph < p2_lfoeff / samplerate) {\n\tp2_mstg = 1;\n}\np2_mfa = p2_mfreq * pow(2, p2_mlfotri * p2_mlfovco * 0.24 + ancents / 1200);\n// ADSR modelled on the SH-101 envelope circuit (timing cap + comparator), times per the SH-101 spec\np2_mtA = p2_matt * 6.7 + 0.0025;\np2_mtD = p2_mdec * 4.7 + 0.0052;\np2_mtR = p2_mrel * 4.7 + 0.0014;\nif (p2_mstg == 1) {\n\tp2_mecap = p2_mecap + (2.2196 - p2_mecap) * (1 - exp(0 - 1 / (p2_mtA * samplerate)));\n\tif (p2_mecap >= 1) {\n\t\tp2_mstg = 2;\n\t}\n} else if (p2_mstg == 2) {\n\tp2_mecap = p2_mecap + (((3.2 + p2_msus * 6.08) * 1.03 - 5) / 4.28 - p2_mecap) * (1 - exp(0 - 1 / (p2_mtD * samplerate)));\n} else if (p2_mstg == 4) {\n\tp2_mecap = p2_mecap * exp(0 - 1 / (p2_mtR * samplerate));\n\tif (abs(p2_mecap) < 0.00001) {\n\t\tp2_mecap = 0;\n\t\tp2_mstg = 0;\n\t}\n}\np2_menvv = clamp(p2_mecap, 0, 1.1);\n// ---- VCO: single phase core ----\np2_mdt = min(p2_mfa / samplerate, 0.45);\np2_mphl = p2_mph;\np2_mph = wrap(p2_mph + p2_mdt, 0, 1);\np2_mwrap = p2_mph < p2_mphl;\np2_msaww = 2 * p2_mph - 1;\nif (p2_mph < p2_mdt) {\n\tp2_msawwq = p2_mph / p2_mdt;\n\tp2_msaww = p2_msaww - (p2_msawwq + p2_msawwq - p2_msawwq * p2_msawwq - 1);\n} else if (p2_mph > 1 - p2_mdt) {\n\tp2_msawwq = (p2_mph - 1) / p2_mdt;\n\tp2_msaww = p2_msaww - (p2_msawwq * p2_msawwq + p2_msawwq + p2_msawwq + 1);\n}\n\n// pulse with PWM (manual / LFO / env)\np2_mpw0 = min(p2_mpw, 1 - p2_mpw);\np2_mpwn = clamp(p2_mpw0 - p2_mpwm * 0.46 * ((p2_mlfotri + 1) * 0.5 * (p2_mpwmsrc > 0.5) * (p2_mpwmsrc < 1.5) + clamp(p2_menvv, 0, 1) * (p2_mpwmsrc > 1.5)), 0.04, 0.5);\np2_mpwid = p2_mpwn + (p2_mpw > 0.5) * (1 - 2 * p2_mpwn);\np2_mphq = wrap(p2_mph + p2_mpwid, 0, 1);\np2_mph2 = wrap(p2_mphq - p2_mpwid, 0, 1);\np2_mpa = (p2_mphq < p2_mdt) * ((p2_mphq / p2_mdt) + (p2_mphq / p2_mdt) - (p2_mphq / p2_mdt) * (p2_mphq / p2_mdt) - 1) + (p2_mphq > 1 - p2_mdt) * (((p2_mphq - 1) / p2_mdt) * ((p2_mphq - 1) / p2_mdt) + ((p2_mphq - 1) / p2_mdt) + ((p2_mphq - 1) / p2_mdt) + 1);\np2_mpb = (p2_mph2 < p2_mdt) * ((p2_mph2 / p2_mdt) + (p2_mph2 / p2_mdt) - (p2_mph2 / p2_mdt) * (p2_mph2 / p2_mdt) - 1) + (p2_mph2 > 1 - p2_mdt) * (((p2_mph2 - 1) / p2_mdt) * ((p2_mph2 - 1) / p2_mdt) + ((p2_mph2 - 1) / p2_mdt) + ((p2_mph2 - 1) / p2_mdt) + 1);\n\np2_mpulv = ((p2_mphq < p2_mpwid) * 2 - 1) + p2_mpa - p2_mpb + 1 - 2 * p2_mpwid;\n// sub oscillator: phase-locked sub-harmonic, clocked by the core's cycle (1oct sq / 2oct sq / 2oct pulse)\np2_msubcnt = p2_msubcnt + p2_mwrap;\np2_msubcnt = p2_msubcnt - 4 * (p2_msubcnt >= 4);\np2_msub1 = ((p2_msubcnt - floor(p2_msubcnt / 2) * 2) < 1) * 2 - 1;\np2_msub2 = (p2_msubcnt < 2) * 2 - 1;\np2_msubp = (p2_msubcnt < 1) * 2 - 1;\np2_msubv = p2_msub1 * (p2_msubtype < 0.5) + p2_msub2 * (p2_msubtype >= 0.5) * (p2_msubtype < 1.5) + p2_msubp * (p2_msubtype >= 1.5);\n// source mixer\np2_mosc = (p2_msaww * p2_msaw + p2_mpulv * p2_mpul + p2_msubv * p2_msublvl + noise() * p2_mnoise) * 0.5;\n// ---- VCF: 24 dB/oct ladder lowpass (self-oscillating) ----\np2_mkf = p2_mcut * pow(2, (p2_mpit - 60) / 12 * p2_mkey);\np2_mfc = p2_mkf * pow(2, p2_menv * 7 * p2_menvv + p2_mlfotri * p2_mlfovcf * 3);\np2_mfc = clamp(p2_mfc, 20, min(samplerate * 0.45, 20000));\np2_mfcs = p2_mfcs + (p2_mfc - p2_mfcs) * (1 - exp(0 - 1 / (0.0003 * samplerate)));\np2_mgg = tan(pi * p2_mfcs / samplerate);\np2_mgk = p2_mgg / (1 + p2_mgg);\np2_mkk = p2_mres * 4.2;\n// zero-delay feedback: predict this sample's ladder output, then feed it back\np2_mg2 = p2_mgk * p2_mgk;\np2_mg4 = p2_mg2 * p2_mg2;\np2_msig = p2_mg2 * p2_mgk * (1 - p2_mgk) * p2_mz1 + p2_mg2 * (1 - p2_mgk) * p2_mz2 + p2_mgk * (1 - p2_mgk) * p2_mz3 + (1 - p2_mgk) * p2_mz4;\np2_my4e = (p2_mg4 * p2_mosc + p2_msig) / (1 + p2_mkk * p2_mg4);\np2_mfin = tanh((p2_mosc - p2_mkk * p2_my4e) * 1.3);\np2_mv1 = (p2_mfin - p2_mz1) * p2_mgk;\np2_my1 = p2_mv1 + p2_mz1;\np2_mz1 = p2_my1 + p2_mv1;\np2_mv2 = (p2_my1 - p2_mz2) * p2_mgk;\np2_my2 = p2_mv2 + p2_mz2;\np2_mz2 = p2_my2 + p2_mv2;\np2_mv3 = (p2_my2 - p2_mz3) * p2_mgk;\np2_my3 = p2_mv3 + p2_mz3;\np2_mz3 = p2_my3 + p2_mv3;\np2_mv4 = (p2_my3 - p2_mz4) * p2_mgk;\np2_my4 = p2_mv4 + p2_mz4;\np2_mz4 = p2_my4 + p2_mv4;\nif (isnan(p2_mz1 + p2_mz2 + p2_mz3 + p2_mz4) || abs(p2_mz4) > 50) {\n\tp2_mz1 = 0;\n\tp2_mz2 = 0;\n\tp2_mz3 = 0;\n\tp2_mz4 = 0;\n\tp2_my4 = 0;\n}\np2_mgsm = p2_mgsm + (p2_mgate - p2_mgsm) * (1 - exp(0 - 1 / (0.003 * samplerate)));\np2_mamp = p2_menvv + (p2_mgsm - p2_menvv) * (p2_mvca > 0.5);\np2_melody = p2_my4 * (1 + p2_mres * 0.6) * p2_mamp * (p2_mvel * 0.0085) * p2_mvol * 2.4 * dbtoa(p2_mlevel) * (p2_mlevel > -69.5);\nout1 = p2_melody;\nout2 = (p2_mstg > 0) || (p2_mgate > 0.5);",
         "fontface": 0,
         "fontname": "<Monospaced>",
         "fontsize": 12.0,
         "numinlets": 1,
         "numoutlets": 2,
         "outlettype": [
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
         "id": "o1",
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
         "id": "o2",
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
       }
      ],
      "lines": [
       {
        "patchline": {
         "source": [
          "cb",
          0
         ],
         "destination": [
          "o1",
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
          "o2",
          0
         ]
        }
       }
      ]
     }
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
      "v-up",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-up",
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
      "v-up",
      1
     ],
     "destination": [
      "v-pv",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-up",
      2
     ],
     "destination": [
      "v-pg",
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
      "v-pv",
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
      "v-pg",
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
      "v-tb",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-tb",
      2
     ],
     "destination": [
      "v-on",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-on",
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
      "v-tb",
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
      "v-add",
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
      "v-off",
      0
     ]
    }
   },
   {
    "patchline": {
     "source": [
      "v-off",
      0
     ],
     "destination": [
      "v-tp",
      0
     ]
    }
   }
  ],
  "autosave": 0
 }
}