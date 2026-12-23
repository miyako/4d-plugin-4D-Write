# Site

The product site of 4D Write, made with Astro and Starlight.

```bash
cd site && npm ci && npm run build
```

`npm run dev` shows it while you edit. The **Site** workflow (`.github/workflows/pages.yml`) publishes it to GitHub Pages; start it by hand.

- `src/content/docs/`: the pages written for the site
- `scripts/sync-content.mjs`: copies the manual, the migration guide, the compatibility page, the tutorial's README and the brochure from the repository before each build
- `scripts/check-links.mjs`: stops the build on a broken link or a missing picture
- `public/gallery/`: pictures of the product, drawn by `python3 tools/render_images.py`
- `src/assets/cover-wide.jpg`: the illustration behind the title, generated. `docs/brochure/images/art/manifest.json` has its model and prompt
