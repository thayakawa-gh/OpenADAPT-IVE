import ast
from importlib import metadata
from pathlib import Path
import ssl
import sys


def bundled_files(analysis: Path) -> set[Path]:
	# PyInstallerの解析結果から、同梱されるモジュール・DLL・データの元ファイルを取り出す。
	# 仮想環境に別途入っている開発ツールや、ビルド環境の絶対パスは配布物に出さない。
	tables = ast.literal_eval(analysis.read_text(encoding="utf-8"))
	files = set()
	for table in tables:
		if not isinstance(table, list):
			continue
		for entry in table:
			if isinstance(entry, tuple) and len(entry) == 3 and isinstance(entry[1], str):
				files.add(Path(entry[1]))
	return files


def collect(analysis: Path, python_license: Path, output: Path):
	files = bundled_files(analysis)
	sections = ["Python " + sys.version.split()[0], python_license.read_text(encoding="utf-8-sig")]
	packages = set()
	for package in sorted(metadata.distributions(), key=lambda item: item.name.lower()):
		# ブートローダーは解析表にPythonモジュールとして現れないため、例外条項も明示的に添付する。
		records = package.files or []
		if package.name.lower() != "pyinstaller" and not any(path.locate() in files for path in records):
			continue
		licenses = []
		for path in records:
			if ".dist-info/" in str(path) and ("/licenses/" in str(path) or
					path.name.lower().startswith(("license", "licence", "notice", "copying", "copyright"))):
				licenses.append(path.read_text(encoding="utf-8-sig"))
		if not licenses:
			raise RuntimeError(f"Missing license for {package.name} {package.version}")
		packages.add(package.name.lower())
		sections.append(f"{package.name} {package.version}")
		sections.extend(dict.fromkeys(licenses))

	# 解析形式が変わった場合に空の一覧で成功させない。
	if not {"mcp", "pyinstaller", "pydantic"} <= packages:
		raise RuntimeError("Incomplete MCP distribution metadata")
	# Pythonが使用するOpenSSLの共有ライブラリはpipの管理外にある。
	# Pythonや依存パッケージに含まれるApache Licenseの本文を共用する。
	if ssl.OPENSSL_VERSION_INFO[0] == 3:
		if not any("Apache License" in text and "Version 2.0, January 2004" in text and
				"END OF TERMS AND CONDITIONS" in text for text in sections):
			raise RuntimeError("Missing Apache License 2.0 for OpenSSL")
		sections.insert(0, ssl.OPENSSL_VERSION + "\nCopyright The OpenSSL Authors. All rights reserved.\n"
				"Apache License, Version 2.0 (full text below)\nhttps://openssl-library.org/")
	output.parent.mkdir(parents=True, exist_ok=True)
	output.write_text("\n\n".join(sections) + "\n", encoding="utf-8")
	print(f"MCP licenses: Python and {len(packages)} packages")


if __name__ == "__main__":
	collect(Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3]))
