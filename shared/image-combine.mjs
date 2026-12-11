import '../web/src/image-format.js';
import E from './embedded-images.mjs';

const { limits } = globalThis.EditHereImage;
const maxInputs = 32;
const copy = {
  en: {
    title: 'Combine images', pages: 'Combine project pages', add: 'Choose images',
    hint: 'Paste screenshots (Ctrl / ⌘ + V), or drop image files here.',
    layout: 'Layout', horizontal: 'Side by side', vertical: 'Stacked', grid: 'Auto grid',
    gap: 'Spacing', background: 'Background', light: 'Light', dark: 'Dark', transparent: 'Transparent',
    align: 'Alignment', start: 'Top / left', center: 'Center', match: 'Match height / width',
    earlier: 'Move earlier', later: 'Move later', remove: 'Remove', cancel: 'Cancel',
    create: 'Create image', loading: 'Reading images…', creating: 'Creating image…',
    empty: 'Add at least two images.', preview: 'Combined image preview', scaled: 'Scaled to fit',
    noImage: 'The clipboard has no image.', tooMany: 'Up to 32 images can be combined.',
    invalid: 'Could not read this image.', unsupported: 'This image format is unsupported.',
    fileLimit: 'The image exceeds 48 MiB.',
    budget: 'The selected images exceed the 96 MiB input limit.',
    tooLarge: 'Could not create the image within the canvas limits. Reduce spacing or use fewer images.',
    workspaceChanged: 'The workspace changed. Reopen Combine images to continue.',
    file: 'Combined image.png',
  },
  'zh-CN': {
    title: '组合图片', pages: '组合项目页面', add: '选择图片',
    hint: '可连续粘贴截图（Ctrl / ⌘ + V），也可将图片文件拖到这里。',
    layout: '布局', horizontal: '横向并排', vertical: '纵向拼接', grid: '自动网格',
    gap: '间距', background: '背景', light: '浅色', dark: '深色', transparent: '透明',
    align: '对齐', start: '顶部 / 左侧', center: '居中', match: '等高 / 等宽',
    earlier: '前移', later: '后移', remove: '移除', cancel: '取消',
    create: '生成图片', loading: '正在读取图片…', creating: '正在生成图片…',
    empty: '请至少添加两张图片。', preview: '组合图片预览', scaled: '已等比缩小',
    noImage: '剪贴板中没有图片。', tooMany: '最多可组合 32 张图片。',
    invalid: '无法读取此图片。', unsupported: '不支持此图片格式。', fileLimit: '图片超过 48 MiB。',
    budget: '所选图片超过 96 MiB 的输入上限。',
    tooLarge: '无法在画布尺寸限制内生成图片。请减小间距或减少图片。',
    workspaceChanged: '工作区已更改，请重新打开组合图片。',
    file: '组合图片.png',
  },
  'zh-TW': {
    title: '組合圖片', pages: '組合專案頁面', add: '選擇圖片',
    hint: '可連續貼上截圖（Ctrl / ⌘ + V），也可將圖片檔案拖到這裡。',
    layout: '版面', horizontal: '橫向並排', vertical: '縱向拼接', grid: '自動網格',
    gap: '間距', background: '背景', light: '淺色', dark: '深色', transparent: '透明',
    align: '對齊', start: '頂部 / 左側', center: '置中', match: '等高 / 等寬',
    earlier: '前移', later: '後移', remove: '移除', cancel: '取消',
    create: '產生圖片', loading: '正在讀取圖片…', creating: '正在產生圖片…',
    empty: '請至少加入兩張圖片。', preview: '組合圖片預覽', scaled: '已等比例縮小',
    noImage: '剪貼簿中沒有圖片。', tooMany: '最多可組合 32 張圖片。',
    invalid: '無法讀取此圖片。', unsupported: '不支援此圖片格式。', fileLimit: '圖片超過 48 MiB。',
    budget: '所選圖片超過 96 MiB 的輸入上限。',
    tooLarge: '無法在畫布尺寸限制內產生圖片。請縮小間距或減少圖片。',
    workspaceChanged: '工作區已變更，請重新開啟組合圖片。',
    file: '組合圖片.png',
  },
};

function layout(images, { direction = 'horizontal', gap = 12, alignment = 'start' } = {}) {
  if (!images.length) return null;
  if (images.some(({ naturalWidth, naturalHeight }) =>
    !globalThis.EditHereImage.validSize(naturalWidth, naturalHeight))) throw new RangeError('Invalid source size');

  const vertical = direction === 'vertical';
  const grid = direction === 'grid';
  const matchHeight = !vertical && !grid;
  const matchSize = alignment === 'match'
    ? Math.min(...images.map(image => matchHeight ? image.naturalHeight : image.naturalWidth))
    : 0;
  const sizes = images.map(({ naturalWidth, naturalHeight }) => {
    const scale = matchSize ? matchSize / (matchHeight ? naturalHeight : naturalWidth) : 1;
    return { width: Math.max(1, Math.round(naturalWidth * scale)), height: Math.max(1, Math.round(naturalHeight * scale)) };
  });
  const cellWidth = Math.max(...sizes.map(size => size.width));
  const cellHeight = Math.max(...sizes.map(size => size.height));
  const columns = Math.ceil(Math.sqrt(sizes.length));
  const offset = (available, used) => alignment === 'start' ? 0 : Math.floor((available - used) / 2);
  let next = 0;
  const rects = sizes.map(({ width, height }, i) => {
    if (grid) return { x: (i % columns) * (cellWidth + gap) + offset(cellWidth, width),
      y: Math.floor(i / columns) * (cellHeight + gap) + offset(cellHeight, height), width, height };
    const position = next;
    next += (vertical ? height : width) + gap;
    return { x: vertical ? offset(cellWidth, width) : position,
      y: vertical ? position : offset(cellHeight, height), width, height };
  });
  const width = grid ? columns * (cellWidth + gap) - gap : vertical ? cellWidth : next - gap;
  const height = grid ? Math.ceil(sizes.length / columns) * (cellHeight + gap) - gap : vertical ? next - gap : cellHeight;
  const scale = Math.min(1, limits.side / Math.max(width, height), Math.sqrt(limits.pixels / width / height));
  const scaled = rects.map(({ x, y, width, height }) => ({
    x: Math.floor(x * scale), y: Math.floor(y * scale),
    width: Math.floor((x + width) * scale) - Math.floor(x * scale),
    height: Math.floor((y + height) * scale) - Math.floor(y * scale),
  }));
  const result = { width: Math.floor(width * scale), height: Math.floor(height * scale), rects: scaled, scale };
  if (!globalThis.EditHereImage.validSize(result.width, result.height) ||
      scaled.some(rect => !rect.width || !rect.height)) throw new RangeError('Combined image exceeds canvas limits');
  return result;
}

function context(canvas, width, height, background) {
  canvas.width = width;
  canvas.height = height;
  const ctx = canvas.getContext('2d');
  ctx.imageSmoothingQuality = 'high';
  if (background) {
    ctx.fillStyle = background;
    ctx.fillRect(0, 0, width, height);
  }
  return ctx;
}

async function drawImage(image, ctx, x, y, width, height) {
  const bitmap = await E.decodeBitmap(image);
  try {
    ctx.drawImage(bitmap, x, y, width, height);
  } finally {
    bitmap.close?.();
  }
}

async function composePng(images, { width, height, rects }, background) {
  const canvas = document.createElement('canvas');
  try {
    const ctx = context(canvas, width, height, background);
    for (const [i, { x, y, width, height }] of rects.entries()) await drawImage(images[i], ctx, x, y, width, height);
    return await new Promise(resolve => canvas.toBlob(resolve, 'image/png'));
  } finally {
    canvas.width = canvas.height = 0;
  }
}

const isOpen = () => !!document.querySelector('dialog.image-combine[open]');

function open({ language, initial = [], readClipboard, onCreate }) {
  if (isOpen()) return;
  const t = copy[language] ?? copy.en;
  const dialog = document.createElement('dialog');
  dialog.className = 'image-combine';
  dialog.setAttribute('aria-labelledby', 'image-combine-title');
  dialog.innerHTML = `
    <h2 id="image-combine-title">${t.title}</h2>
    <div class="image-combine-options">
      <label>${t.layout}<select name="direction"><option value="horizontal">${t.horizontal}</option><option value="vertical">${t.vertical}</option><option value="grid">${t.grid}</option></select></label>
      <label>${t.gap}<select name="gap"><option value="0">0 px</option><option value="12" selected>12 px</option><option value="24">24 px</option></select></label>
      <label>${t.background}<select name="background"><option value="#ffffff">${t.light}</option><option value="#22262e">${t.dark}</option><option value="">${t.transparent}</option></select></label>
      <label>${t.align}<select name="alignment"><option value="start">${t.start}</option><option value="center">${t.center}</option><option value="match">${t.match}</option></select></label>
    </div>
    <div class="image-combine-main">
      <section class="image-combine-inputs">
        <button class="button secondary image-combine-add" autofocus>${t.add}</button>
        <input type="file" accept="image/*,.tif,.tiff,.heic,.heif" multiple hidden>
        <p>${t.hint}</p><ol></ol>
      </section>
      <div class="image-combine-preview"><p></p><canvas role="img" aria-label="${t.preview}" hidden></canvas></div>
    </div>
    <footer><span role="status"></span><button class="button secondary image-combine-cancel">${t.cancel}</button>
      <button class="button primary image-combine-create">${t.create}</button></footer>`;
  const find = selector => dialog.querySelector(selector);
  const list = find('ol'), input = find('input'), preview = find('canvas'), details = find('.image-combine-preview p');
  const status = find('[role="status"]'), add = find('.image-combine-add');
  const cancel = find('.image-combine-cancel'), create = find('.image-combine-create');
  const options = () => ({
    direction: find('[name="direction"]').value,
    gap: Number(find('[name="gap"]').value),
    alignment: find('[name="alignment"]').value,
    background: find('[name="background"]').value,
  });
  const images = [];
  let pending = 0, creating = false, dragged = null, plan, queue = Promise.resolve();
  function update() {
    const { background, ...settings } = options();
    try {
      plan = layout(images, settings);
      details.textContent = plan ? `${plan.width} × ${plan.height} px${plan.scale < 1 ? ' · ' + t.scaled : ''}` : t.empty;
    } catch {
      plan = null;
      details.textContent = t.tooLarge;
    }
    preview.hidden = !plan;
    create.disabled = !plan || images.length < 2 || !!pending || creating;
    if (!plan) return;
    const scale = Math.min(1, 680 / plan.width, 320 / plan.height);
    const ctx = context(preview, Math.max(1, Math.ceil(plan.width * scale)), Math.max(1, Math.ceil(plan.height * scale)), background);
    plan.rects.forEach(({ x, y, width, height }, i) =>
      ctx.drawImage(images[i].thumbnail, x * scale, y * scale, width * scale, height * scale));
  }
  function move(from, to) {
    if (creating || from === to) return;
    const row = list.children[from], focused = row.contains(document.activeElement) ? document.activeElement : null;
    images.splice(to, 0, images.splice(from, 1)[0]);
    list.insertBefore(row, list.children[from < to ? to + 1 : to] ?? null);
    focused?.focus();
    update();
  }
  function appendRow(image) {
    const row = document.createElement('li');
    row.draggable = true;
    row.ondragstart = event => { dragged = image; event.dataTransfer.setData('text/plain', image.name); };
    row.ondragend = () => { dragged = null; };
    const name = document.createElement('span');
    name.textContent = name.title = image.name;
    row.append(image.thumbnail, name);
    function rowButton(symbol, label, action) {
      const button = document.createElement('button');
      button.className = 'button secondary';
      button.textContent = symbol;
      button.title = label;
      button.setAttribute('aria-label', `${label} · ${image.name}`);
      button.onclick = () => { if (!creating) action(images.indexOf(image)); };
      row.append(button);
    }
    rowButton('↑', t.earlier, index => { if (index > 0) move(index, index - 1); });
    rowButton('↓', t.later, index => { if (index < images.length - 1) move(index, index + 1); });
    rowButton('×', t.remove, index => {
      images.splice(index, 1);
      (row.nextElementSibling?.querySelector('button') ?? row.previousElementSibling?.querySelector('button') ?? add).focus();
      row.remove();
      update();
    });
    list.append(row);
  }
  function enqueue(load) {
    if (creating) return;
    // Read each clipboard immediately, then append batches in the order they arrived.
    const batch = Promise.resolve().then(load).then(value => ({ value }), error => ({ error }));
    pending++;
    status.textContent = t.loading;
    update();
    queue = queue.then(async () => {
      const failure = [];
      try {
        const { value, error } = await batch;
        if (error) throw error;
        for (const getFile of value) {
          if (!dialog.open) return;
          if (images.length >= maxInputs) { failure.push(t.tooMany); break; }
          let file;
          try {
            file = await getFile();
            const [image] = await E.readFiles([file], images);
            const scale = Math.min(1, 256 / Math.max(image.naturalWidth, image.naturalHeight));
            const thumbnail = document.createElement('canvas');
            const ctx = context(thumbnail, Math.ceil(image.naturalWidth * scale), Math.ceil(image.naturalHeight * scale));
            await drawImage(image, ctx, 0, 0, thumbnail.width, thumbnail.height);
            if (!dialog.open) return;
            image.thumbnail = thumbnail;
            images.push(image);
            appendRow(image);
            update();
          } catch (error) {
            const why = { file_too_large: t.fileLimit, budget_exceeded: t.budget,
              unsupported_format: t.unsupported }[error?.code] ?? t.invalid;
            failure.push(file?.name ? `${file.name} · ${why}` : why);
          }
        }
        if (!value.length) failure.push(t.noImage);
      } catch (error) {
        failure.push(error?.message || t.invalid);
      } finally {
        pending--;
        if (dialog.open) {
          status.textContent = failure.length ? failure.join(' · ') : pending ? t.loading : '';
          update();
        }
      }
    });
  }
  const addFiles = files => enqueue(() => files.map(file => () => file));
  add.onclick = () => input.click();
  input.onchange = () => { if (input.files.length) addFiles([...input.files]); input.value = ''; };
  dialog.onchange = event => { if (event.target instanceof HTMLSelectElement) update(); };
  dialog.addEventListener('paste', event => {
    event.preventDefault();
    event.stopPropagation();
    const files = [...event.clipboardData?.files ?? []];
    if (!files.length) files.push(...[...event.clipboardData?.items ?? []].map(item => item.getAsFile()).filter(Boolean));
    if (files.length || !readClipboard) addFiles(files);
    else enqueue(async () => (await readClipboard()).map(file => () => file));
  });
  if (readClipboard) dialog.addEventListener('keydown', event => {
    if (!(event.ctrlKey || event.metaKey) || event.shiftKey || event.altKey || event.key.toLowerCase() !== 'v') return;
    event.preventDefault();
    if (!event.repeat) enqueue(async () => (await readClipboard()).map(file => () => file));
  });
  for (const type of ['dragenter', 'dragleave', 'dragover', 'drop']) dialog.addEventListener(type, event => {
    event.preventDefault();
    event.stopPropagation();
    if (type !== 'drop' || creating) return;
    const files = [...event.dataTransfer.files];
    if (files.length) addFiles(files);
    else if (dragged) {
      const target = Array.from(list.children).indexOf(event.target.closest('li'));
      if (target >= 0) move(images.indexOf(dragged), target);
      dragged = null;
    }
  });
  cancel.onclick = () => dialog.close();
  dialog.oncancel = event => { if (creating) event.preventDefault(); };
  dialog.onclose = () => dialog.remove();
  create.onclick = async () => {
    if (create.disabled) return;
    const { background } = options();
    creating = true;
    dialog.querySelectorAll('button,select').forEach(element => { element.disabled = true; });
    status.textContent = t.creating;
    try {
      const blob = await composePng(images, plan, background).catch(() => null);
      if (!blob?.size) { status.textContent = t.tooLarge; return; }
      if (blob.size > limits.bytes) { status.textContent = t.fileLimit; return; }
      await onCreate(new File([blob], t.file, { type: 'image/png' }));
      dialog.close();
    } catch (error) {
      status.textContent = error?.message || t.tooLarge;
    } finally {
      creating = false;
      if (dialog.open) {
        dialog.querySelectorAll('button,select').forEach(element => { element.disabled = false; });
        update();
      }
    }
  };
  document.body.append(dialog);
  dialog.showModal();
  update();
  if (initial.length) enqueue(() => initial);
}

const imageCombine = { layout, open, isOpen, copy };
export default imageCombine;
