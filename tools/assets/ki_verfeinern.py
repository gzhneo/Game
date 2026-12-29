#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""AI refinement by diffusion for build_texture_tiers.py.

Takes the 4x results of a GAN upscaler (for example realesrgan-x4plus) and lets Stable Diffusion 1.5 with the
ControlNet "Tile" (lllyasviel/control_v11f1e_sd15_tile) add plausible surface details -- the method
of "Ultimate SD Upscale": img2img with low strength, the ControlNet holds shape and colour to the source image.
Computed in overlapping 512 tiles, softly blended.

Does NOT run with the system Python, but in a separate environment with PyTorch (ROCm or CUDA) and diffusers,
e.g. <GZH_WERKZEUGE>\\ki-venv. Hugging Face downloads models on the first run into HF_HOME (default here
<GZH_WERKZEUGE>\\hf-cache): stable-diffusion-v1-5/stable-diffusion-v1-5 (CreativeML OpenRAIL-M) and
lllyasviel/control_v11f1e_sd15_tile (OpenRAIL). The tool passes none of it on.

    <ki-python> tools/assets/ki_verfeinern.py --ein <ordner> --aus <ordner> [--staerke 0.35] [--staerken datei.json]

Resuming: every finished file is written atomically and skipped on the next run. --staerken names a separate strength
per file name (0 = copy only), otherwise --staerke applies.
"""
import argparse
import json
import os
import shutil
import sys
import time

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import pfade  # noqa: E402

PROMPT = "highly detailed game texture, sharp focus, realistic materials, fine surface detail, best quality"
NEGATIVE = "blurry, soft, lowres, jpeg artifacts, text, letters, watermark, cartoon, painting"


def tiles(n, tile, overlap):
    if n <= tile:
        return [0]
    step = tile - overlap
    pos = list(range(0, n - tile + 1, step))
    if pos[-1] + tile < n:
        pos.append(n - tile)
    return pos


def refine(pipe, gen, img, strength, steps, tile=512, overlap=64, seed=1):
    """img: HxWx3 uint8 (4x result). Overlapping tiles, weight linear to the tile edge."""
    import torch
    h, w = img.shape[:2]
    if h < 64 or w < 64:
        return img
    th, tw = min(tile, h), min(tile, w)
    # SD needs multiples of 8
    th, tw = th - th % 8, tw - tw % 8
    out = np.zeros((h, w, 3), np.float32)
    wsum = np.zeros((h, w, 1), np.float32)
    ramp = lambda n: np.minimum(np.minimum(np.arange(n) + 1, np.arange(n)[::-1] + 1), overlap).astype(np.float32)
    wgt = np.minimum(ramp(th)[:, None], ramp(tw)[None, :])[..., None]
    for y in tiles(h, th, overlap):
        for x in tiles(w, tw, overlap):
            crop = Image.fromarray(np.ascontiguousarray(img[y:y + th, x:x + tw]))
            gen.manual_seed(seed)
            with torch.no_grad():
                r = pipe(prompt=PROMPT, negative_prompt=NEGATIVE, image=crop, control_image=crop, strength=strength,
                         num_inference_steps=steps, guidance_scale=6.0, controlnet_conditioning_scale=1.0,
                         generator=gen, height=th, width=tw).images[0]
            out[y:y + th, x:x + tw] += np.asarray(r, np.float32) * wgt
            wsum[y:y + th, x:x + tw] += wgt
    res = img.astype(np.float32).copy()
    m = wsum[..., 0] > 0
    res[m] = out[m] / wsum[m]
    return np.clip(np.rint(res), 0, 255).astype(np.uint8)


def lesbar(path):
    """Only a completely readable output counts as finished; a power failure can leave a half-written file despite atomic renaming
    (this happened on 2026-09-24). It is recomputed."""
    if not os.path.exists(path):
        return False
    try:
        with Image.open(path) as im:
            im.load()
        return True
    except Exception:
        os.remove(path)
        return False


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--ein", required=True)
    ap.add_argument("--aus", required=True)
    ap.add_argument("--staerke", type=float, default=0.35)
    ap.add_argument("--staerken", help="JSON {file name: strength}")
    ap.add_argument("--schritte", type=int, default=30, help="steps at strength 1 (effective: steps x strength)")
    a = ap.parse_args()
    if pfade.werkzeuge(pflicht=False):
        os.environ.setdefault("HF_HOME", pfade.werkzeuge("hf-cache"))
    import torch
    from diffusers import ControlNetModel, StableDiffusionControlNetImg2ImgPipeline
    per = json.load(open(a.staerken)) if a.staerken else {}
    os.makedirs(a.aus, exist_ok=True)
    todo = [f for f in sorted(os.listdir(a.ein)) if f.lower().endswith(".png") and not lesbar(os.path.join(a.aus, f))]
    print(f"Refining: {len(todo)} images open", flush=True)
    if not todo:
        return 0
    cn = ControlNetModel.from_pretrained("lllyasviel/control_v11f1e_sd15_tile", torch_dtype=torch.float16)
    pipe = StableDiffusionControlNetImg2ImgPipeline.from_pretrained(
        "stable-diffusion-v1-5/stable-diffusion-v1-5", controlnet=cn, variant="fp16", torch_dtype=torch.float16,
        safety_checker=None, requires_safety_checker=False).to("cuda" if torch.cuda.is_available() else "cpu")
    pipe.set_progress_bar_config(disable=True)
    gen = torch.Generator(pipe.device)
    t0 = time.time()
    for i, f in enumerate(todo):
        src, dst = os.path.join(a.ein, f), os.path.join(a.aus, f)
        s = float(per.get(f, a.staerke))
        if s <= 0:
            shutil.copyfile(src, dst + ".tmp")
        else:
            img = np.asarray(Image.open(src).convert("RGB"))
            Image.fromarray(refine(pipe, gen, img, s, a.schritte)).save(dst + ".tmp", format="PNG")
        os.replace(dst + ".tmp", dst)
        if (i + 1) % 50 == 0 or i + 1 == len(todo):
            el = time.time() - t0
            print(f"  {i + 1}/{len(todo)}, {el:.0f} s, about {el / (i + 1) * (len(todo) - i - 1) / 60:.0f} min left", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
