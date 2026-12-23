# OpenADAPTのPREBUILT_PARSER_CONFIGに指定する。単体のTreeと、読取専用の2・3入力Joinを使う。
openadapt_add_prebuilt_parser(NAME DTree CONTAINERS DTree)
openadapt_add_prebuilt_parser(NAME ConstJRR CONTAINERS DTree DTree CONST)
openadapt_add_prebuilt_parser(NAME ConstJRRR CONTAINERS DTree DTree DTree CONST)
