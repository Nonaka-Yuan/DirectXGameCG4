// 配るフォルダを作る: <出力先>/exe（そのまま動く exe と素材と .NET）と <出力先>/project（ビルドできるソース）。docs/design/games.md の「配る」
//
//   node project/tools/package/package.mjs [--game Sandbox] [--config Debug] [--out <フォルダ>] [--pdb] [--no-project] [--no-smoke] [--build] [--layout]
//
// - exe/ は exe の隣に EwanEngine/（shaders・resources）と Games/<ゲーム>/（game.json・resources）を置いた形。exe は自分の隣から素材を見つける。
// - ゲームの C# は作ってある dll（game_scripts/<ゲーム>/）を入れ、.cs と .csproj は入れない（遊ぶ PC で作り直そうとしない）。
// - .NET の実行環境を exe/dotnet/ に入れる（遊ぶ PC に .NET が無くても動く。エンジンは dotnet/ があれば先に使う）。
// - 素材とソースは git に入っている物だけ（ログ・パネルの配置・LivePP・generated/ は入らない）。**コミットしていない変更は入らない。**
// - --build で、先にその構成の EwanEditor をビルドする（MSBuild は vswhere で探す。動いている exe と同じ構成は、exe を掴まれていて作れない）。
// - --layout で、ゲームのフォルダの今の imgui.ini（パネルの配置・文字の大きさ）を exe/ に入れる（Debug だけ意味がある。無ければテンプレの配置で始まる）。
// - エディタのメニューの File →「配布物を作る...」の窓も、この命令を呼ぶ（Debug/PackageWindow）。
// - 最後に exe/ を、PC の .NET SDK を見えなくした状態で起動テストする（同梱の .NET で C# が読めるかまで）。
import { execFileSync, spawnSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const repo = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..', '..', '..');
const args = process.argv.slice(2);
const option = (name, fallback) => {
  const i = args.indexOf(name);
  return i >= 0 && i + 1 < args.length ? args[i + 1] : fallback;
};
const flag = (name) => args.includes(name);

const game = option('--game', 'Sandbox');
const config = option('--config', 'Debug');
const out = path.resolve(option('--out', path.join(repo, 'generated', 'package', `${game}_${config}`)));
const exeDir = path.join(out, 'exe');
const projectDir = path.join(out, 'project');
const built = path.join(repo, 'generated', 'outputs', 'EwanEditor', config);

const step = (text) => console.log(`[package] ${text}`);
const fail = (text) => { console.error(`[package] ERROR: ${text}`); process.exit(1); };
// 思わぬ失敗も、1行の ERROR で出す（エディタの窓は ERROR の行を赤くする）
process.on('uncaughtException', (e) => fail(e && e.message ? e.message : String(e)));
const git = (...a) => execFileSync('git', a, { cwd: repo, encoding: 'utf8', maxBuffer: 64 * 1024 * 1024 });

function copyFile(from, to) {
  fs.mkdirSync(path.dirname(to), { recursive: true });
  fs.copyFileSync(from, to);
}
function copyDir(from, to, skip = () => false) {
  for (const entry of fs.readdirSync(from, { withFileTypes: true })) {
    const a = path.join(from, entry.name), b = path.join(to, entry.name);
    if (skip(entry.name, entry.isDirectory())) { continue; }
    if (entry.isDirectory()) { copyDir(a, b, skip); } else { copyFile(a, b); }
  }
}
/** git に入っているファイルだけを、リポジトリからの同じ相対の場所へ写す */
function copyTracked(repoRelative, toRoot, mapPath = (p) => p) {
  const files = git('ls-files', '-z', '--', repoRelative).split('\0').filter(Boolean);
  let copied = 0;
  const missing = [];
  for (const file of files) {
    // git に入っていても、作業フォルダで消してある物（コミットしていない削除）は入れない
    if (!fs.existsSync(path.join(repo, file))) { missing.push(file); continue; }
    copyFile(path.join(repo, file), path.join(toRoot, mapPath(file)));
    ++copied;
  }
  if (missing.length) { console.warn(`[package] 注意: 消してあるファイル ${missing.length} 個は入れません（${missing.slice(0, 3).join(', ')}${missing.length > 3 ? ' ほか' : ''}）`); }
  return copied;
}
function sizeOf(dir) {
  let total = 0;
  for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
    const p = path.join(dir, entry.name);
    total += entry.isDirectory() ? sizeOf(p) : fs.statSync(p).size;
  }
  return total;
}
const mb = (bytes) => `${(bytes / 1048576).toFixed(0)} MB`;

// ---- ビルド（--build） ----
if (flag('--build')) {
  step(`EwanEditor を ${config} でビルドする`);
  const vswhere = path.join(process.env['ProgramFiles(x86)'] || 'C:\\Program Files (x86)', 'Microsoft Visual Studio', 'Installer', 'vswhere.exe');
  let msbuild = '';
  if (fs.existsSync(vswhere)) {
    msbuild = execFileSync(vswhere, ['-latest', '-prerelease', '-products', '*', '-requires', 'Microsoft.Component.MSBuild', '-find', 'MSBuild\\**\\Bin\\MSBuild.exe'],
      { encoding: 'utf8' }).split(/\r?\n/).find(Boolean) || '';
  }
  if (!msbuild || !fs.existsSync(msbuild)) { fail('MSBuild が見つかりません（Visual Studio 2026 を入れてください）'); }
  const result = spawnSync(msbuild, [path.join(repo, 'project', 'DirectXGameCG.slnx'), '/t:EwanEditor', `/p:Configuration=${config}`, '/p:Platform=x64', '/m', '/v:minimal', '/nologo'],
    { stdio: 'inherit', env: { ...process.env, VSLANG: '1033' } }); // 英語で出す（日本語はパイプの先で文字化けするため）
  if (result.status !== 0) { fail(`ビルドに失敗しました（終了コード ${result.status}）。${config} の EwanEditor が動いていれば閉じてください`); }
}

// ---- 確かめる ----
if (!fs.existsSync(path.join(built, 'EwanEditor.exe'))) { fail(`${built}\\EwanEditor.exe がありません。先に ${config} でビルドしてください`); }
const gameDir = path.join(repo, 'Games', game);
if (!fs.existsSync(path.join(gameDir, 'game.json'))) { fail(`Games/${game}/game.json がありません`); }
const dirty = git('status', '--porcelain').trim();
if (dirty) { console.warn('[package] 注意: コミットしていない変更があります。素材とソースは git に入っている物だけを写すので、その変更は入りません'); }

fs.rmSync(out, { recursive: true, force: true });
fs.mkdirSync(exeDir, { recursive: true });

// ---- exe/ ----
step(`exe/ を作る（${config}）`);
for (const name of fs.readdirSync(built)) {
  if (name.endsWith('.exe') || name.endsWith('.dll') || (flag('--pdb') && name.endsWith('.pdb'))) { copyFile(path.join(built, name), path.join(exeDir, name)); }
}
copyDir(path.join(built, 'scripts'), path.join(exeDir, 'scripts'), (name) => !flag('--pdb') && name.endsWith('.pdb'));

// エンジンの素材（シェーダ・フォント・テンプレート）
const engineFiles = copyTracked('project/EwanEngine/shaders', exeDir, (p) => p.replace(/^project\//, ''))
  + copyTracked('project/EwanEngine/resources', exeDir, (p) => p.replace(/^project\//, ''));
step(`  エンジンの素材 ${engineFiles} 個`);

// ゲーム: game.json と resources（.cs と .csproj は入れない）
const gameOut = path.join(exeDir, 'Games', game);
const gameFiles = copyTracked(`Games/${game}/resources`, exeDir);
const gameJson = JSON.parse(fs.readFileSync(path.join(gameDir, 'game.json'), 'utf8'));

// ゲームの C#: このソースから作り直して game_scripts/<ゲーム>/ へ（古い dll を入れないように）
const csproj = fs.existsSync(path.join(gameDir, 'scripts')) ? fs.readdirSync(path.join(gameDir, 'scripts')).find((f) => f.endsWith('.csproj')) : undefined;
if (csproj) {
  const assembly = path.basename(csproj, '.csproj');
  step(`  ゲームの C#（${assembly}）を作る`);
  const scriptsOut = path.join(exeDir, 'game_scripts', game);
  const result = spawnSync('dotnet', ['build', path.join(gameDir, 'scripts', csproj), '-c', config, '-o', scriptsOut, '-nologo', '-v', 'q'], { encoding: 'utf8' });
  if (result.status !== 0) { fail(`ゲームの C# が作れません\n${result.stdout}\n${result.stderr}`); }
  for (const name of fs.readdirSync(scriptsOut)) {
    // エンジンの C# は exe/scripts/ の1つを使う（2つあると型が別物になる）。pdb は --pdb のときだけ
    if (name.startsWith('EwanEngine.Scripting.') || (!flag('--pdb') && name.endsWith('.pdb'))) { fs.rmSync(path.join(scriptsOut, name), { recursive: true, force: true }); }
  }
  gameJson.scripts = assembly; // csproj が無くても、どの dll を読むか分かるように
}
fs.mkdirSync(gameOut, { recursive: true });
fs.writeFileSync(path.join(gameOut, 'game.json'), JSON.stringify(gameJson, null, 2) + '\n');
fs.writeFileSync(path.join(exeDir, 'last_game.txt'), game);
step(`  ゲームの素材 ${gameFiles} 個`);

// .NET の実行環境（host/fxr と Microsoft.NETCore.App の 10 の最新）と、配るときに要るライセンスの文
step('  .NET の実行環境を入れる');
const runtimes = execFileSync('dotnet', ['--list-runtimes'], { encoding: 'utf8' }).split(/\r?\n/)
  .map((line) => line.match(/^Microsoft\.NETCore\.App (10\.\d+\.\d+) \[(.+)\]$/)).filter(Boolean);
if (runtimes.length === 0) { fail('.NET 10 の実行環境（Microsoft.NETCore.App 10.x）が見つかりません'); }
const [, version, sharedDir] = runtimes.sort((a, b) => a[1].localeCompare(b[1], undefined, { numeric: true })).at(-1);
const dotnetRoot = path.resolve(sharedDir, '..', '..');
copyDir(path.join(sharedDir, version), path.join(exeDir, 'dotnet', 'shared', 'Microsoft.NETCore.App', version));
const fxrVersions = fs.readdirSync(path.join(dotnetRoot, 'host', 'fxr')).sort((a, b) => a.localeCompare(b, undefined, { numeric: true }));
copyDir(path.join(dotnetRoot, 'host', 'fxr', fxrVersions.at(-1)), path.join(exeDir, 'dotnet', 'host', 'fxr', fxrVersions.at(-1)));
for (const name of ['LICENSE.txt', 'ThirdPartyNotices.txt']) {
  if (fs.existsSync(path.join(dotnetRoot, name))) { copyFile(path.join(dotnetRoot, name), path.join(exeDir, 'dotnet', name)); }
}
step(`  .NET ${version}（host/fxr ${fxrVersions.at(-1)}）`);
step(`exe/ ${mb(sizeOf(exeDir))}`);

// ---- project/ ----
if (!flag('--no-project')) {
  step('project/ を作る（git に入っている物だけ）');
  const tar = path.join(out, 'project.tar');
  git('archive', '--format=tar', '-o', tar, 'HEAD');
  fs.mkdirSync(projectDir, { recursive: true });
  // Windows の tar（Git Bash の tar は "C:\..." を別の機械の名前と読んでしまう）
  const windowsTar = path.join(process.env.SystemRoot || 'C:\\Windows', 'System32', 'tar.exe');
  execFileSync(fs.existsSync(windowsTar) ? windowsTar : 'tar', ['-xf', tar, '-C', projectDir]);
  fs.rmSync(tar);
  // 旧 API のゲーム（ThrustLimit はソリューションの外・Convoy は中）は配る物に要らない。外し、ソリューションからも Convoy の行を消す
  for (const old of ['ThrustLimit', 'Convoy']) { fs.rmSync(path.join(projectDir, 'project', old), { recursive: true, force: true }); }
  const slnx = path.join(projectDir, 'project', 'DirectXGameCG.slnx');
  if (fs.existsSync(slnx)) {
    const text = fs.readFileSync(slnx, 'utf8');
    const kept = text.split(/\r?\n/).filter((line) => !/Path="(Convoy|ThrustLimit)\//.test(line)).join(text.includes('\r\n') ? '\r\n' : '\n');
    fs.writeFileSync(slnx, kept);
  }
  step('  旧いゲーム（ThrustLimit・Convoy）は入れない');
  step(`project/ ${mb(sizeOf(projectDir))}`);
}

// ---- 起動テスト: PC の .NET SDK とインストールした .NET を見えなくして、exe/ だけで動くか ----
if (!flag('--no-smoke')) {
  step('起動テスト（同梱の .NET だけで）');
  const env = { ...process.env };
  delete env.DOTNET_ROOT;
  env.PATH = (env.PATH || env.Path || '').split(';').filter((p) => !/dotnet/i.test(p)).join(';');
  env.Path = env.PATH;
  // 窓口の名前を変える（エディタの窓から作るとき、エディタの窓口とぶつからないように）
  const smoke = spawnSync(path.join(exeDir, 'EwanEditor.exe'), ['-game', game, '-smoke', '-frames', '120', '-screenshot', 'logs/package_smoke.png', '-pipe', 'ewanengine_package_smoke'],
    { cwd: gameOut, env, timeout: 5 * 60 * 1000 });
  const logs = fs.existsSync(path.join(gameOut, 'logs')) ? fs.readdirSync(path.join(gameOut, 'logs')).filter((f) => f.endsWith('.log')) : [];
  const log = logs.length ? fs.readFileSync(path.join(gameOut, 'logs', logs.sort().at(-1)), 'utf8') : '';
  const problems = log.split(/\r?\n/).filter((l) => l.includes('[Problem]'));
  const bundled = log.includes('[Script] .NET: bundled');
  const dotnetLine = log.split(/\r?\n/).find((l) => l.includes('[Script] .NET:'));
  if (dotnetLine) { step(`  ${dotnetLine.trim()}`); }
  const scripts = /\[Script\] loaded .* from /.test(log);
  // 起動テストで増えた物（ログ・画面の取り込み）は消す（配る物に入れない）。絵だけ out に残す
  if (fs.existsSync(path.join(gameOut, 'logs', 'package_smoke.png'))) { copyFile(path.join(gameOut, 'logs', 'package_smoke.png'), path.join(out, 'package_smoke.png')); }
  for (const extra of ['logs', 'imgui.ini', 'editor_scenes.json', 'Dumps']) { fs.rmSync(path.join(gameOut, extra), { recursive: true, force: true }); }
  for (const extra of ['logs', 'Dumps']) { fs.rmSync(path.join(exeDir, extra), { recursive: true, force: true }); }
  if (smoke.status !== 0 || problems.length || !bundled || !scripts) {
    fail(`起動テストに落ちました（終了コード ${smoke.status}・同梱の .NET ${bundled ? '使った' : '使っていない'}・C# ${scripts ? '読めた' : '読めない'}）\n${problems.slice(0, 10).join('\n')}`);
  }
  step(`起動テストに通った（同梱の .NET・C# を読めた・問題 0）。絵: ${path.join(out, 'package_smoke.png')}`);
}

// ---- パネルの配置（--layout）: 起動テストが imgui.ini を消した後に写す ----
if (flag('--layout')) {
  const ini = path.join(gameDir, 'imgui.ini');
  if (config === 'Release') {
    step('パネルの配置は入れない（Release はエディタが無い）');
  } else if (fs.existsSync(ini)) {
    copyFile(ini, path.join(gameOut, 'imgui.ini'));
    step('パネルの配置（imgui.ini）を入れた');
  } else {
    console.warn(`[package] 注意: Games/${game}/imgui.ini がありません（配った先はエンジンのテンプレの配置で始まる）`);
  }
}

step(`できた: ${out}`);
console.log(`  exe/      そのまま動く（${path.join('exe', 'EwanEditor.exe')} を起動。ゲームは ${game}）`);
if (!flag('--no-project')) { console.log('  project/  ビルドできるソース（Visual Studio 2026・.NET 10 SDK が要る）'); }
console.log('  ReadMe は自分で書いて足してください（要る物・操作・ビルドの仕方）');
