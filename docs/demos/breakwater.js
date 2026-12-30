const breakwater = {
  "shifts": [
    0.195,
    0.122,
    0.063,
    0,
    -0.069,
    -0.215
  ],
  "tones": [
    {
      "tarnish": "#240F13",
      "old": "#531C1A",
      "new": "#943625"
    },
    {
      "tarnish": "#462016",
      "old": "#953C17",
      "new": "#D57732"
    },
    {
      "tarnish": "#763511",
      "old": "#CD701C",
      "new": "#F7BA50"
    }
  ],
  "recipe": {
    "ao_radius_m": 0.067,
    "ao_samples": 32,
    "decals": [
      {
        "axis": "z",
        "image": "sea.png",
        "kind": "image",
        "min_facing": 0.28,
        "name": "field",
        "opacity": 0.98,
        "roughness": 0.74,
        "select": {
          "part": "Oak"
        },
        "size_m": [
          0.76,
          0.76
        ]
      },
      {
        "axis": "z",
        "height_m": 0.0035,
        "image": "sea-depth.png",
        "kind": "height",
        "min_facing": 0.28,
        "name": "grain",
        "select": {
          "part": "Oak"
        },
        "size_m": [
          0.76,
          0.76
        ]
      },
      {
        "axis": "-z",
        "image": "heart.png",
        "kind": "image",
        "min_facing": 0.28,
        "name": "planks",
        "opacity": 0.98,
        "roughness": 0.78,
        "select": {
          "part": "Oak"
        },
        "size_m": [
          0.76,
          0.76
        ]
      },
      {
        "axis": "-z",
        "height_m": 0.0034,
        "image": "heart-depth.png",
        "kind": "height",
        "min_facing": 0.28,
        "name": "hewn",
        "select": {
          "part": "Oak"
        },
        "size_m": [
          0.76,
          0.76
        ]
      },
      {
        "axis": "z",
        "depth_m": 0.135,
        "image": "scars.png",
        "kind": "image",
        "metallic": 0.83,
        "min_facing": 0.23,
        "name": "strikes",
        "roughness": 0.32,
        "select": {
          "material": "Iron"
        },
        "size_m": [
          0.84,
          0.84
        ]
      },
      {
        "axis": "z",
        "depth_m": 0.135,
        "height_m": 0.00265,
        "image": "scars-depth.png",
        "kind": "height",
        "min_facing": 0.23,
        "name": "pitting",
        "select": {
          "material": "Iron"
        },
        "size_m": [
          0.84,
          0.84
        ]
      }
    ],
    "layers": [
      {
        "axis": "y",
        "bump_m": 0.00059,
        "color": "#525D66",
        "dirt": 0.14,
        "grain": 0.73,
        "grime": 0.39,
        "metallic": 0.93,
        "name": "steel",
        "roughness": 0.39,
        "scale_m": 0.023,
        "scratches": 0.21,
        "select": {
          "material": "Iron"
        },
        "substrate": "#D5CDC1",
        "substrate_metallic": 0.97,
        "substrate_roughness": 0.29,
        "wear": 0.93,
        "width_m": 0.006
      },
      {
        "color": "#34312C",
        "name": "guards",
        "roughness": 0.52,
        "select": {
          "part": "Seats"
        }
      },
      {
        "color": "#2C2523",
        "name": "shadow",
        "select": {
          "part": "Liner"
        }
      },
      {
        "bump_m": 0.00056,
        "color": "#717880",
        "name": "guard",
        "scale_m": 0.028,
        "select": {
          "part": "Umbo"
        },
        "width_m": 0.009
      },
      {
        "color": "#462016",
        "grain": 0.81,
        "metallic": 0.22,
        "name": "tarnish",
        "roughness": 0.68,
        "scratches": 0.14,
        "select": {
          "material": "Iron"
        },
        "use_mask": "rust",
        "wear": 0.8
      },
      {
        "color": "#953C17",
        "metallic": 0.025,
        "name": "old",
        "roughness": 0.85,
        "select": {
          "material": "Iron"
        },
        "use_mask": "ember"
      },
      {
        "color": "#D57732",
        "metallic": 0.02,
        "name": "new",
        "opacity": 0.8,
        "roughness": 0.79,
        "select": {
          "material": "Iron"
        },
        "use_mask": "scale"
      },
      {
        "bump_m": 0.00024,
        "color": "#CEA053",
        "dirt": 0.21,
        "grain": 0.68,
        "metallic": 0.81,
        "name": "gilt",
        "roughness": 0.4,
        "scale_m": 0.019,
        "scratches": 0.24,
        "select": {
          "material": "Gilt"
        },
        "substrate": "#F0D5A1",
        "substrate_metallic": 0.89,
        "substrate_roughness": 0.24,
        "wear": 0.87,
        "width_m": 0.003
      },
      {
        "bump_m": 0.00029,
        "color": "#BD8C48",
        "dirt": 0.28,
        "grain": 0.5,
        "metallic": 0.83,
        "name": "studs",
        "roughness": 0.38,
        "scale_m": 0.019,
        "select": {
          "material": "Brass"
        },
        "substrate": "#FCD68C",
        "substrate_metallic": 0.94,
        "substrate_roughness": 0.27,
        "wear": 0.8,
        "width_m": 0.005
      },
      {
        "color": "#603720",
        "metallic": 0.57,
        "name": "aged",
        "opacity": 0.94,
        "roughness": 0.57,
        "select": {
          "material": "Brass"
        },
        "use_mask": "brass_age"
      },
      {
        "color": "#604019",
        "metallic": 0.54,
        "name": "leaf",
        "opacity": 0.86,
        "roughness": 0.61,
        "select": {
          "material": "Gilt"
        },
        "use_mask": "brass_age"
      },
      {
        "bump_m": 0.00026,
        "color": "#633221",
        "dirt": 0.39,
        "grain": 0.86,
        "grime": 0.76,
        "metallic": 0,
        "name": "grip",
        "roughness": 0.57,
        "scale_m": 0.019,
        "scratches": 0.14,
        "select": {
          "material": "Leather"
        },
        "substrate": "#CC8150",
        "substrate_metallic": 0,
        "substrate_roughness": 0.46,
        "wear": 0.83,
        "width_m": 0.003
      },
      {
        "bump_m": 0.00019,
        "color": "#493020",
        "dirt": 0.21,
        "grain": 0.78,
        "grime": 0.59,
        "metallic": 0,
        "name": "timber",
        "roughness": 0.84,
        "scale_m": 0.019,
        "scratches": 0.25,
        "select": {
          "material": "Timber"
        },
        "substrate": "#937055",
        "substrate_metallic": 0,
        "substrate_roughness": 0.75,
        "wear": 0.8,
        "width_m": 0.005
      }
    ],
    "masks": [
      {
        "name": "body",
        "op": "noise",
        "scale_m": 0.103,
        "seed": 838
      },
      {
        "name": "bloom",
        "op": "noise",
        "scale_m": 0.049,
        "seed": 96
      },
      {
        "name": "crumb",
        "op": "noise",
        "scale_m": 0.013,
        "seed": 323
      },
      {
        "name": "flake",
        "op": "noise",
        "scale_m": 0.006,
        "seed": 13
      },
      {
        "name": "pores",
        "op": "noise",
        "scale_m": 0.0017,
        "seed": 38
      },
      {
        "a": "body",
        "b": "bloom",
        "name": "rustbed",
        "op": "mix",
        "weight": 0.54
      },
      {
        "a": "rustbed",
        "b": "crumb",
        "name": "spreading",
        "op": "mix",
        "weight": 0.3
      },
      {
        "a": "spreading",
        "b": "flake",
        "name": "mottling",
        "op": "mix",
        "weight": 0.25
      },
      {
        "a": "mottling",
        "b": "pores",
        "name": "speck",
        "op": "mix",
        "weight": 0.19
      },
      {
        "mask_range": [
          0.98,
          0.39
        ],
        "name": "damp",
        "op": "ao"
      },
      {
        "a": "speck",
        "b": "damp",
        "name": "decay",
        "op": "mix",
        "weight": 0.16
      },
      {
        "a": "decay",
        "mask_range": [
          0.386,
          0.43
        ],
        "name": "rust",
        "op": "copy"
      },
      {
        "a": "decay",
        "mask_range": [
          0.429,
          0.554
        ],
        "name": "ember",
        "op": "copy"
      },
      {
        "mask_range": [
          0.34,
          0.74
        ],
        "name": "fire",
        "op": "noise",
        "scale_m": 0.009,
        "seed": 122
      },
      {
        "a": "ember",
        "b": "fire",
        "name": "scale",
        "op": "multiply"
      },
      {
        "a": "decay",
        "mask_range": [
          0.429,
          0.554
        ],
        "name": "brass_age",
        "op": "copy"
      }
    ],
    "resolution": 2048,
    "seed": 2237,
    "uv_padding": 4
  }
};
