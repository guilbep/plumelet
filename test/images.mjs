// node test/images.mjs [seconds] [program] [images…]: images of every kind come
// out right, and about as small as the plugin's sharp makes them. Then broken
// ones, for some seconds: no crash. QUICK=1 leaves out most of the large images.
import { spawnSync } from "node:child_process";
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { basename, dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import sharp from "sharp";

const root = dirname(dirname(fileURLToPath(import.meta.url)));
const [seconds = 20, program = join(root, "build/shrink"), ...files] = process.argv.slice(2);
const work = mkdtempSync(join(tmpdir(), "plumelet-images-"));
const [input, small, webp] = ["in", "small", "webp"].map((name) => join(work, name));

// A picture with soft and sharp parts, and a little noise
const drawing = (width, height, channels) => {
  const pixels = Buffer.alloc(width * height * channels);
  let seed = 1;
  for (let y = 0, i = 0; y < height; y++) {
    for (let x = 0; x < width; x++) {
      seed = (seed * 48271) % 2147483647;
      const noise = (seed % 9) - 4;
      const inside = (x - width / 2) ** 2 + (y - height / 3) ** 2 < (width * height) / 16;
      const colour = [(x / width) * 200 + 20, (y / height) * 180 + 40, inside ? 220 : 90];
      const alpha = Math.min(255, Math.round((x / width) * 400));
      const gray = (colour[0] + colour[1] + colour[2]) / 3;
      const all = channels < 3 ? [gray + noise, alpha] : [...colour.map((v) => v + noise), alpha];
      for (let c = 0; c < channels; c++) pixels[i++] = Math.max(0, Math.min(255, all[c]));
    }
  }
  return sharp(pixels, { raw: { width, height, channels } });
};
const flat = (width, height) =>
  sharp({ create: { width, height, channels: 3, background: "#3366cc" } }).composite([
    {
      input: {
        create: { width: width >> 1, height: height >> 1, channels: 3, background: "#ffcc00" },
      },
    },
  ]);

const photo = () => drawing(403, 277, 3);
const large = (channels = 3) => drawing(1503, 1007, channels);
const cases = {
  "large.jpg": large().jpeg({ quality: 95 }),
  "large-profile.jpg": large().withIccProfile("p3").jpeg({ quality: 95 }),
  "large-gray.jpg": large(1).toColourspace("b-w").jpeg({ quality: 95 }),
  "large-turned.jpg": large().withMetadata({ orientation: 6 }).jpeg({ quality: 95 }),
  "large-alpha-profile.png": drawing(1101, 333, 4).withIccProfile("p3").png(),
  "large-flat.png": flat(1301, 755).png(),
  "1x1.png": flat(2, 2).resize(1, 1).png(),
  "1x1.jpg": flat(2, 2).resize(1, 1).jpeg(),
  "9x1.jpg": drawing(9, 1, 3).jpeg(),
  "1x17.png": drawing(1, 17, 3).png(),
  "17x33.jpg": drawing(17, 33, 3).jpeg({ quality: 100 }),
  "photo.jpg": photo().jpeg({ quality: 95 }),
  "photo-small.jpg": photo().jpeg({ quality: 50 }),
  "photo-444.jpg": photo().jpeg({ quality: 95, chromaSubsampling: "4:4:4" }),
  "photo-progressive.jpg": photo().jpeg({ quality: 95, progressive: true }),
  "gray.jpg": drawing(303, 201, 1).toColourspace("b-w").jpeg({ quality: 95 }),
  "profile.jpg": photo().withIccProfile("p3").jpeg({ quality: 95 }),
  "photo.png": photo().png(),
  "photo-interlaced.png": photo().png({ progressive: true }),
  "alpha.png": drawing(203, 101, 4).png(),
  "gray.png": drawing(303, 201, 1).toColourspace("b-w").png(),
  "gray-alpha.png": drawing(303, 201, 2).png(),
  "deep.png": photo().toColourspace("rgb16").png(),
  "flat.png": flat(640, 480).png(),
  "palette.png": photo().png({ palette: true, colours: 16 }),
  "profile.png": photo().withIccProfile("p3").png(),
};
for (let way = 1; way <= 8; way++) {
  cases[`turned-${way}.jpg`] = photo().withMetadata({ orientation: way }).jpeg({ quality: 95 });
}

const pixelsOf = async (data) => {
  const { data: pixels, info } = await sharp(data)
    .autoOrient()
    .flatten({ background: "#888" })
    .toColourspace("srgb")
    .raw()
    .toBuffer({ resolveWithObject: true });
  const gray = new Float64Array(info.width * info.height);
  for (let i = 0; i < gray.length; i++) {
    const at = i * info.channels;
    gray[i] =
      info.channels < 3
        ? pixels[at]
        : pixels[at] * 0.299 + pixels[at + 1] * 0.587 + pixels[at + 2] * 0.114;
  }
  return { gray, size: `${info.width}x${info.height}` };
};
// In decibels: 30 is a little off, 40 takes a close look
const likeness = (a, b) => {
  let lost = 0;
  for (let i = 0; i < a.gray.length; i++) lost += (a.gray[i] - b.gray[i]) ** 2;
  return lost ? 10 * Math.log10(65025 / (lost / a.gray.length)) : 99;
};

const problems = [];
const totals = { small: 0, sharp: 0, webp: 0, sharpWebp: 0 };
const originals = [];
let compared = 0;
const check = async (name, original) => {
  originals.push(original);
  writeFileSync(input, original);
  const { status, stderr } = spawnSync(program, [input, small, webp], { encoding: "utf8" });
  if (status) return problems.push(`${name}: ${status} ${stderr}`);
  // Asked for only the WebP: the same one, and nothing else. Of grey ones both.
  const files = () =>
    [webp, ...[480, 800, 1200].map((size) => `${webp}-${size}`)].map((f) => readFileSync(f));
  const [all, kept] = [files(), readFileSync(small)];
  spawnSync(program, [input, small, webp], { env: { ...process.env, ONLY_WEBP: "1" } });
  if (files().some((file, i) => !file.equals(all[i]))) problems.push(`${name}: another WebP alone`);
  if (readFileSync(small).length && !/gray.*jpg/.test(name))
    problems.push(`${name}: made for nothing`);
  writeFileSync(small, kept);
  const upright = sharp(original).autoOrient();
  const theirs = {
    small: await (
      original[0] === 0xff
        ? upright.clone().jpeg({ quality: 85, progressive: true, mozjpeg: true })
        : upright.clone().png({ quality: 85, compressionLevel: 9, effort: 7 })
    ).toBuffer(),
    webp: await upright.clone().webp({ quality: 75, effort: 6 }).toBuffer(),
  };
  const before = await pixelsOf(original);
  for (const [kind, file] of Object.entries({ small, webp })) {
    let ours = readFileSync(file);
    if (kind === "small" && !ours.length) ours = original;
    const pixels = await pixelsOf(ours);
    const reference = await pixelsOf(theirs[kind]);
    const [like, wanted] = [likeness(before, pixels), likeness(before, reference)];
    if (pixels.size !== before.size) problems.push(`${name}, ${kind}: ${pixels.size}`);
    else if (like < Math.min(wanted - 2.5, 38))
      problems.push(`${name}, ${kind}: ${like.toFixed(1)} dB, sharp ${wanted.toFixed(1)}`);
    if (name.startsWith("large")) continue;
    totals[kind] += ours.length;
    totals[kind === "small" ? "sharp" : "sharpWebp"] += theirs[kind].length;
  }
  // The same image with less pixels, and a smaller file
  const { autoOrient } = await sharp(original).metadata();
  for (const size of [480, 800, 1200]) {
    const ours = readFileSync(`${webp}-${size}`);
    if (!ours.length) {
      if (name.startsWith("large") && name !== "large-flat.png" && size <= autoOrient.width * 0.8)
        problems.push(`${name}: none of ${size}`);
      continue;
    }
    const exact = await upright.clone().resize(size).png().toBuffer();
    const [pixels, wanted] = [await pixelsOf(ours), await pixelsOf(exact)];
    const reference = await pixelsOf(
      await sharp(exact).webp({ quality: 75, effort: 6 }).toBuffer(),
    );
    if (size > autoOrient.width * 0.8) problems.push(`${name}: ${size} of ${autoOrient.width}`);
    if (ours.length > readFileSync(webp).length * 0.9) problems.push(`${name}: ${size} is no use`);
    const [w, h] = [pixels.size, wanted.size].map((text) => text.split("x").map(Number));
    if (w[0] !== size || Math.abs(w[1] - h[1]) > 1) {
      problems.push(`${name}: ${pixels.size} for ${wanted.size}`);
    } else if (w[1] === h[1]) {
      const [like, theirs] = [likeness(wanted, pixels), likeness(wanted, reference)];
      if (like < Math.min(theirs - 3, 36))
        problems.push(`${name}, ${size}: ${like.toFixed(1)} dB, sharp ${theirs.toFixed(1)}`);
    }
    compared++;
  }
};
for (const [name, image] of Object.entries(cases)) {
  if (process.env.QUICK && /^large-(profile|gray|turned|alpha)/.test(name)) continue;
  await check(name, await image.toBuffer());
}

// Tiny, and says that it has 182 million pixels
const huge = await flat(400, 277).jpeg().toBuffer();
let frame = 2;
while (huge[frame + 1] !== 0xc0) frame += 2 + huge.readUInt16BE(frame + 2);
huge.writeUInt16BE(13000, frame + 5);
huge.writeUInt16BE(14000, frame + 7);
writeFileSync(input, huge);
if (spawnSync(program, [input, small, webp]).status !== 1)
  problems.push("a false size is believed");

for (const file of files) await check(basename(file), readFileSync(file));
if (totals.small > totals.sharp * 1.2 || totals.webp > totals.sharpWebp * 1.1)
  problems.push("larger than sharp's");
console.log(
  `${originals.length} images and ${compared} smaller sizes: ${totals.small} bytes (sharp ${totals.sharp}), WebP ${totals.webp} (${totals.sharpWebp})`,
);

const random = (n) => Math.floor(Math.random() * n);
const stop = Date.now() + seconds * 1000;
const little = originals.filter((image) => image.length < 40000);
let broken = 0;
let refused = 0;
while (Date.now() < stop && !problems.length) {
  let image = Buffer.from(little[random(little.length)]);
  for (let i = random(6); i >= 0; i--) {
    // Most of what can go wrong is at the start
    const at = random(random(2) ? Math.min(700, image.length) : image.length);
    if (random(3)) image[at] = random(2) ? random(256) : image[at] ^ (1 << random(8));
    else if (random(2))
      image = Buffer.concat([image.subarray(0, at), image.subarray(at + random(30))]);
    else image = image.subarray(0, image.length - random(200));
    if (image.length < 20) break;
  }
  writeFileSync(input, image);
  const { status, signal, stderr } = spawnSync(program, [input, small, webp], {
    encoding: "utf8",
    timeout: 60000,
  });
  broken++;
  if (status === 1 && !stderr) refused++;
  else if (status || signal) {
    writeFileSync(join(tmpdir(), "broken-image"), image);
    problems.push(
      `${signal ?? status}, with ${join(tmpdir(), "broken-image")}: ${stderr.slice(0, 3000)}`,
    );
  }
}
console.log(`${broken} broken images: ${refused} refused, the others made something of`);
rmSync(work, { recursive: true });
for (const problem of problems) console.log(problem);
process.exitCode = problems.length ? 1 : 0;
