const keeperSession = {
  "calls": [
    {
      "step": "brief",
      "name": "inspect",
      "arguments": {
        "source": "game.sculta"
      },
      "result": {
        "parts": 110,
        "triangles": 23796,
        "materials": [
          "Bronze",
          "Carbon",
          "Casting",
          "Chrome",
          "Hull",
          "Lens",
          "Nitrile",
          "Pilot",
          "Porcelain",
          "Steel"
        ]
      }
    },
    {
      "step": "brief",
      "name": "preview",
      "arguments": {
        "view": "front",
        "size": 960,
        "recipe_file": "original.json",
        "inline": false,
        "out": "hk-original.png",
        "skybox": "hangar_interior_2k.hdr",
        "sky_rotation": 235,
        "backdrop": "studio"
      },
      "result": {
        "parts": 110,
        "triangles": 23796,
        "resolution": 2048,
        "normalMap": true,
        "displacementMap": false,
        "lint": [],
        "out": "hk-original.png"
      }
    },
    {
      "step": "edit",
      "name": "eval",
      "arguments": {
        "code": "set enamel color=#F56B28\nset tide opacity=.82\nset plate text=\"HK-08\"\nset id text=\"08\"",
        "strict": true
      },
      "result": {
        "parts": 110,
        "triangles": 23796,
        "changes": {
          "added": [],
          "moved": [],
          "removed": [],
          "settings": [],
          "updated": [
            "enamel",
            "id",
            "plate",
            "tide"
          ]
        },
        "resolution": 2048,
        "normalMap": true,
        "displacementMap": false,
        "lint": []
      }
    },
    {
      "step": "edit",
      "name": "preview",
      "arguments": {
        "view": "front",
        "size": 960,
        "inline": false,
        "out": "hk-orange.png",
        "skybox": "hangar_interior_2k.hdr",
        "sky_rotation": 235,
        "backdrop": "studio"
      },
      "result": {
        "parts": 110,
        "triangles": 23796,
        "resolution": 2048,
        "normalMap": true,
        "displacementMap": false,
        "lint": [],
        "out": "hk-orange.png"
      }
    },
    {
      "step": "inspect",
      "name": "preview",
      "arguments": {
        "view": "back",
        "size": 960,
        "zoom": 3.2,
        "focus": [
          0.595,
          0.59
        ],
        "inline": false,
        "out": "hk-tight.png",
        "skybox": "hangar_interior_2k.hdr",
        "sky_rotation": 235,
        "backdrop": "studio"
      },
      "result": {
        "parts": 110,
        "triangles": 23796,
        "resolution": 2048,
        "normalMap": true,
        "displacementMap": false,
        "lint": [],
        "out": "hk-tight.png"
      }
    },
    {
      "step": "inspect",
      "name": "eval",
      "arguments": {
        "code": "set id size_m=[.064,.038] center=[.5,.88]",
        "strict": true
      },
      "result": {
        "parts": 110,
        "triangles": 23796,
        "changes": {
          "added": [],
          "moved": [],
          "removed": [],
          "settings": [],
          "updated": [
            "id"
          ]
        },
        "resolution": 2048,
        "normalMap": true,
        "displacementMap": false,
        "lint": []
      }
    },
    {
      "step": "inspect",
      "name": "preview",
      "arguments": {
        "view": "back",
        "size": 960,
        "zoom": 3.2,
        "focus": [
          0.595,
          0.59
        ],
        "inline": false,
        "out": "hk-fitted.png",
        "skybox": "hangar_interior_2k.hdr",
        "sky_rotation": 235,
        "backdrop": "studio"
      },
      "result": {
        "parts": 110,
        "triangles": 23796,
        "resolution": 2048,
        "normalMap": true,
        "displacementMap": false,
        "lint": [],
        "out": "hk-fitted.png"
      }
    },
    {
      "step": "inspect",
      "name": "preview",
      "arguments": {
        "view": "front",
        "size": 960,
        "zoom": 3.25,
        "focus": [
          0.406,
          0.545
        ],
        "inline": false,
        "out": "hk-plate.png",
        "skybox": "hangar_interior_2k.hdr",
        "sky_rotation": 235,
        "backdrop": "studio"
      },
      "result": {
        "parts": 110,
        "triangles": 23796,
        "resolution": 2048,
        "normalMap": true,
        "displacementMap": false,
        "lint": [],
        "out": "hk-plate.png"
      }
    },
    {
      "step": "failure",
      "name": "bake",
      "arguments": {
        "high_source": "keeper.sculta",
        "match_parts": true,
        "cage_m": 0.001,
        "max_projection_miss": 0,
        "godot": true,
        "out": "rejected"
      },
      "result": {
        "error": "Projection miss fraction 0.8350665557404326 for 'Keeper/Engine/feed' exceeds max_projection_miss 0.0. Inspect channel=issues and check alignment or cage_m.",
        "help": {
          "topic": "normals"
        },
        "stateUnchanged": true,
        "tool": "bake"
      }
    },
    {
      "step": "failure",
      "name": "preview",
      "arguments": {
        "view": "front",
        "size": 960,
        "channel": "issues",
        "zoom": 2.15,
        "focus": [
          0.295,
          0.327
        ],
        "high_source": "keeper.sculta",
        "match_parts": true,
        "cage_m": 0.001,
        "inline": false,
        "out": "hk-misses.png"
      },
      "result": {
        "parts": 110,
        "triangles": 23796,
        "resolution": 2048,
        "normalMap": true,
        "displacementMap": true,
        "lint": [
          {
            "code": "projectionMisses",
            "count": 417094,
            "hint": "See atlas.projection.byPart and magenta areas in channel=issues. Check part paths, alignment and cage_m."
          }
        ],
        "out": "hk-misses.png",
        "atlas": {
          "projection": {
            "byPart": {
              "Keeper/Engine/feed": {
                "changedTexels": 1584,
                "crossPartTexels": 0,
                "hitTexels": 1586,
                "missFraction": 0.8350665557404326,
                "missedTexels": 8030
              }
            },
            "changedTexels": 204526,
            "crossPartTexels": 0,
            "hitTexels": 2135988,
            "missFraction": 0.16336882246633677,
            "missedTexels": 417094,
            "unmatchedParts": []
          }
        }
      }
    },
    {
      "step": "repair",
      "name": "preview",
      "arguments": {
        "view": "front",
        "size": 960,
        "channel": "issues",
        "zoom": 2.15,
        "focus": [
          0.295,
          0.327
        ],
        "cage_m": 0.01,
        "max_projection_miss": 0,
        "inline": false,
        "out": "hk-clear.png"
      },
      "result": {
        "parts": 110,
        "triangles": 23796,
        "resolution": 2048,
        "normalMap": true,
        "displacementMap": true,
        "lint": [],
        "out": "hk-clear.png",
        "atlas": {
          "projection": {
            "byPart": {
              "Keeper/Engine/feed": {
                "changedTexels": 9614,
                "crossPartTexels": 0,
                "hitTexels": 9616,
                "missFraction": 0.0,
                "missedTexels": 0
              }
            },
            "changedTexels": 426267,
            "crossPartTexels": 0,
            "hitTexels": 2553082,
            "missFraction": 0.0,
            "missedTexels": 0,
            "unmatchedParts": []
          }
        }
      }
    },
    {
      "step": "repair",
      "name": "preview",
      "arguments": {
        "view": "front",
        "size": 960,
        "zoom": 2.15,
        "focus": [
          0.295,
          0.327
        ],
        "inline": false,
        "out": "hk-hose.png",
        "skybox": "hangar_interior_2k.hdr",
        "sky_rotation": 235,
        "backdrop": "studio"
      },
      "result": {
        "parts": 110,
        "triangles": 23796,
        "resolution": 2048,
        "normalMap": true,
        "displacementMap": true,
        "lint": [],
        "out": "hk-hose.png",
        "atlas": {
          "projection": {
            "byPart": {
              "Keeper/Engine/feed": {
                "changedTexels": 9614,
                "crossPartTexels": 0,
                "hitTexels": 9616,
                "missFraction": 0.0,
                "missedTexels": 0
              }
            },
            "changedTexels": 426267,
            "crossPartTexels": 0,
            "hitTexels": 2553082,
            "missFraction": 0.0,
            "missedTexels": 0,
            "unmatchedParts": []
          }
        }
      }
    },
    {
      "step": "export",
      "name": "bake",
      "arguments": {
        "view": "front",
        "size": 960,
        "skybox": "hangar_interior_2k.hdr",
        "sky_rotation": 235,
        "backdrop": "studio",
        "cage_m": 0.01,
        "max_projection_miss": 0,
        "godot": true,
        "out": "baked"
      },
      "result": {
        "parts": 110,
        "triangles": 23796,
        "files": [
          "model.glb",
          "baseColor.png",
          "orm.png",
          "preview.png",
          "recipe.json",
          "manifest.json",
          "normal.png",
          "displacement.png",
          "art-1.png",
          "art-2.png"
        ],
        "resolution": 2048,
        "normalMap": true,
        "displacementMap": true,
        "lint": [],
        "out": "baked",
        "atlas": {
          "projection": {
            "byPart": {
              "Keeper/Engine/feed": {
                "changedTexels": 9614,
                "crossPartTexels": 0,
                "hitTexels": 9616,
                "missFraction": 0.0,
                "missedTexels": 0
              }
            },
            "changedTexels": 426267,
            "crossPartTexels": 0,
            "hitTexels": 2553082,
            "missFraction": 0.0,
            "missedTexels": 0,
            "unmatchedParts": []
          }
        }
      }
    }
  ],
  "sha256": {
    "model.glb": "51bb4c1789bcdada630a2a016719c829296ce750603ff4eea4a758eeac88c59c",
    "normal.png": "7beccdc3e0aabc9732edc1290ce624a8946d26a20ff6f26c6b93e7e2f4e93f88",
    "displacement.png": "dd90281cfcf0e8fdf478ac7b360184dd1b636224c948043071e92dd1895d0f27"
  }
};
