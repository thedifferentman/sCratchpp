# scrate 静态包仓库

`dist/` 是完整站点，可直接打开 `index.html` 浏览，也可用普通静态 HTTP 服务提供给 scrate。默认域名为 `scrate.shapy.cn`。站点不需要前端依赖、数据库或账户。

## 本地预览

在仓库根目录执行以下命令。

```sh
python website/build_catalog.py --check
python -m http.server 8173 --bind 127.0.0.1 --directory website/dist
```

打开 <http://127.0.0.1:8173/>。按 `/` 聚焦搜索框，按分类或体积筛选。选中包后可切换版本、复制 TOML、跟随依赖链接和查看 SHA-256。使用 `#package-console@0.2.1` 可直接定位到历史版本。

在新的测试项目中运行 `scrate install --registry http://127.0.0.1:8173` 可验证下载。锁文件固定仓库来源，请勿对正式项目直接切换仓库。

## 发布新版本

1. 更新包清单和依赖版本。确保依赖的版本也在仓库内，已发布的 ZIP 和索引保持不可变。
2. 运行 `scrate pack --manifest include/events/sCrpp.toml --output-dir website/dist` 生成对应包和索引。
3. 执行 `python website/build_catalog.py`。脚本检查索引身份、ZIP 的 SHA-256、内部清单、传递依赖的准确版本，按语义版本从高到低生成 `dist/catalog.js`。
4. 新增包可在 `dist/site.js` 补充分类和中文说明，并在 `index.html` 中增加图标。未配置的包使用默认文案及图标。
5. 执行 `python website/build_catalog.py --check` 并提交生成的目录、索引和 ZIP。该检查也已接入 CTest。

托管时保留整个 `dist/` 的目录结构及 ZIP 原始字节。scrate 仍直接读取 `index/<包名>/<版本>.json` 和 `packages/<包名>/<版本>/<包名>-<版本>.zip`。不存在的路径必须返回 404，不能重写到首页。
