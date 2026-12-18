/*! @file */
/*
	Copyright (C) 2018-2026, Sakura Editor Organization

	SPDX-License-Identifier: Zlib
*/
#include "StdAfx.h"
#include "window/CMainStatusBar.h"

#include "apiwrap/CommonControl.h"
#include "apiwrap/DarkMode.h"
#include "charset/CCodeFactory.h"
#include "config/app_constants.h"
#include "window/CEditWnd.h"

#include <format>
#include <ranges>
#include <string_view>

#include "CSelectLang.h"

inline CMySize GetTextExtentPoint32W(
	HDC hdc,
	std::wstring_view text
)
{
	SIZE sz{};
	::GetTextExtentPoint32W(
		hdc,
		std::data(text),
		int(std::size(text)),
		&sz
	);
	return sz;
}

void ShowCodeBox()
{
	// 表示対象コードセット種別のリスト
	const std::array targetCodes{
		CODE_SJIS,
		CODE_JIS,
		CODE_EUC,
		CODE_LATIN1,
		CODE_UNICODE,
		CODE_UTF8,
		CODE_CESU8,
	};

	const auto layoutPos = GetCaret().GetCaretLayoutPos();

	// カーソル位置の文字列を取得
	const CLayout*	pcLayout;
	CLogicInt		nLineLen;

	const auto pLine = GetLayoutMgr().GetLineStr( layoutPos.y, &nLineLen, &pcLayout );
	if (!pLine) return;

	// 指定された桁に対応する行のデータ内の位置を調べる
	const auto& view = GetActiveView();
	const auto nIdx = view.LineColumnToIndex(pcLayout, layoutPos.x);
	if (nLineLen <= nIdx ||
		nLineLen - (pcLayout->GetLayoutEol().GetLen() ? 1 : 0) <= nIdx)
	{
		return;
	}

	// -- -- -- -- キャレット位置の文字情報 -> caretChar -- -- -- -- //
	std::wstring caretChar{ L"?" };
	if (const auto nCharChars = (int)CNativeW::GetSizeOfChar( pLine, nLineLen, nIdx );
		0 < nCharChars &&
		nCharChars <= nLineLen - nIdx)
	{
		caretChar.assign(&pLine[nIdx], nCharChars);
	}

	// 一時的に表示方法の設定を変更する
	CommonSetting_Statusbar sStatusbar;
	sStatusbar.m_bDispUniInSjis		= false;
	sStatusbar.m_bDispUniInJis		= false;
	sStatusbar.m_bDispUniInEuc		= false;
	sStatusbar.m_bDispUtf8Codepoint	= false;
	sStatusbar.m_bDispSPCodepoint	= true;

	// コードポイント部（サロゲートペアも）
	auto charAsCodePoint = CMainStatusBar::UnicodeToHex(CODE_UNICODE, caretChar, sStatusbar);

	sStatusbar.m_bDispSPCodepoint = false;

	std::map<ECodeType, std::wstring> charAsCodes{};
	for (const auto& i : targetCodes) {
		charAsCodes[i] = CMainStatusBar::UnicodeToHex(i, caretChar, sStatusbar);
	}

	// L"文字:\t\t%ls (%s)\n\nSJIS:\t\t%s\nJIS:\t\t%s\nEUC:\t\t%s\nLatin1:\t\t%s\nUTF-16:\t\t%s\nUTF-8:\t\t%s\nCESU-8:\t\t%s"
	const auto msg = strprintf(
		LS(STR_ERR_DLGEDITWND13),
		caretChar,
		charAsCodePoint,
		charAsCodes[CODE_SJIS],
		charAsCodes[CODE_JIS],
		charAsCodes[CODE_EUC],
		charAsCodes[CODE_LATIN1],
		charAsCodes[CODE_UNICODE],
		charAsCodes[CODE_UTF8],
		charAsCodes[CODE_CESU8]
	);

	// メッセージボックス表示
	MessageBoxS(msg);
}

/*!
 * 文字コードの16進表示
 *
 * ステータスバー表示用に文字を16進表記に変換する
 *
 * @param [in] eCodeType 文字コードセット種別
 * @param [in] wide 表示する文字
 * @param [in] sStatusBar 共通設定 ステータスバー
 */
/* static */ std::wstring CMainStatusBar::UnicodeToHex(
	ECodeType eCodeType,
	std::wstring_view wide,
	const CommonSetting_Statusbar& sStatusBar
)
{
	// この例外が出る場合、使い方が誤っているので、呼出元を修正すること。
	if (wide.empty()) throw std::invalid_argument("wide is required");

	const auto pCode = CCodeFactory::CreateCodeBase(eCodeType);

	// 出力先バッファを確保する
	std::wstring buffer(32, L'\0');

	// Hex変換
	if (const auto ret = pCode->UnicodeToHex(std::data(wide), int(std::size(wide)), std::data(buffer), &sStatusBar);
		ret != RESULT_COMPLETE)
	{
		// うまくコードが取れなかった
		buffer = L"-";
	}
	else {
		// 出力先バッファのサイズを調整する
		buffer.resize(::wcsnlen(buffer.c_str(), std::size(buffer)));
	}

	return buffer;
}

CMainStatusBar::CMainStatusBar(CEditWnd* pOwner)
: m_pOwner(pOwner)
{
}

//	キーワード：ステータスバー順序
/* ステータスバー作成 */
void CMainStatusBar::CreateStatusBar()
{
	if( m_hwndStatusBar )return;

	/* ステータスバー */
	m_hwndStatusBar = ::CreateWindowExW(
		WS_EX_RIGHT | WS_EX_COMPOSITED,
		STATUSCLASSNAME,
		nullptr,
		WS_CHILD/* | WS_VISIBLE*/ | SBARS_SIZEGRIP,	// 2007.03.08 ryoji WS_VISIBLE 除去
		0, 0, 0, 0, // X, Y, nWidth, nHeight
		m_pOwner->GetHwnd(),
		HMENU(size_t(IDW_STATUSBAR)),
		m_pOwner->GetAppInstance(),
		nullptr
	);

	AttachWnd(m_hwndStatusBar);

	//	Nov. 8, 2003 genta
	//	初期状態ではすべての部分が「枠あり」だが，メッセージエリアは枠を描画しないようにしている
	//	ため，初期化時の枠が変な風に残ってしまう．初期状態で枠を描画させなくするため，
	//	最初に「枠無し」状態を設定した後でバーの分割を行う．
	SetStatusText(0, SBT_NOBORDERS, L"");

	DarkMode::setStatusBarCtrlSubclass(m_hwndStatusBar);

	/* プログレスバー */
	m_hwndProgressBar = ::CreateWindowExW(
		WS_EX_TOOLWINDOW,
		PROGRESS_CLASS,
		nullptr,
		WS_CHILD /*|  WS_VISIBLE*/,
		3,
		5,
		150,
		13,
		m_hwndStatusBar,
		HMENU(size_t(IDW_PROGRESSBAR)),
		m_pOwner->GetAppInstance(),
		nullptr
	);

	DarkMode::setProgressBarCtrlSubclass(m_hwndProgressBar);

	CMyRect rc{};
	::GetWindowRect(m_hwndStatusBar, &rc);

	m_nStatusBarHeight = rc.Height();

	if( nullptr != m_pOwner->m_cFuncKeyWnd.GetHwnd() ){
		m_pOwner->m_cFuncKeyWnd.SizeBox_ONOFF( FALSE );
	}

	//スプリッターの、サイズボックスの位置を変更
	m_pOwner->m_cSplitterWnd.DoSplit( -1, -1);
}

/* ステータスバー破棄 */
void CMainStatusBar::DestroyStatusBar()
{
	::DestroyWindow( m_hwndStatusBar );
	m_hwndStatusBar = nullptr;

	if( nullptr != m_pOwner->m_cFuncKeyWnd.GetHwnd() ){
		bool bSizeBox;
		if( GetDllShareData().m_Common.m_sWindow.m_nFUNCKEYWND_Place == 0 ){	/* ファンクションキー表示位置／0:上 1:下 */
			/* サイズボックスの表示／非表示切り替え */
			bSizeBox = false;
		}
		else{
			bSizeBox = true;
			/* ステータスパーを表示している場合はサイズボックスを表示しない */
			if( nullptr != m_hwndStatusBar ){
				bSizeBox = false;
			}
		}
		m_pOwner->m_cFuncKeyWnd.SizeBox_ONOFF( bSizeBox );
	}
	//スプリッターの、サイズボックスの位置を変更
	m_pOwner->m_cSplitterWnd.DoSplit( -1, -1 );
}

/*!
	@brief メッセージの表示
	
	指定されたメッセージをステータスバーに表示する．
	メニューバー右端に入らないものや，桁位置表示を隠したくないものに使う
	
	呼び出し前にSendStatusMessage2IsEffective()で処理の有無を
	確認することで無駄な処理を省くことが出来る．

	@param msg [in] 表示するメッセージ
	@date 2005.07.09 genta 新規作成
	
	@sa SendStatusMessage2IsEffective
*/
void CMainStatusBar::SendStatusMessage2( const WCHAR* msg )
{
	if( nullptr != m_hwndStatusBar ){
		SetStatusText(0, SBT_NOBORDERS, msg);
	}
}

/*!
	@brief 文字列をステータスバーの指定されたパートに表示する
	
	@param nIndex [in] パートのインデクス
	@param nOption [in] 描画オペレーションタイプ
	@param pszText [in] 表示テキスト
	@param textLen [in] 表示テキストの文字数
*/
bool CMainStatusBar::SetStatusText(int nIndex, int nOption, const WCHAR* pszText, size_t textLen /* = SIZE_MAX */)
{
	if( !m_hwndStatusBar ){
		return false;
	}

	// StatusBar_SetText 関数を呼びだすかどうかを判定する
	// （StatusBar_SetText は SB_SETTEXT メッセージを SendMessage で送信する）
	bool bDraw = true;
	do {
		// オーナードローの場合は SB_SETTEXT メッセージを無条件に発行するように判定
		// 本来表示に変化が無い場合には呼び出さない方が表示のちらつきが減るので好ましいが
		// 判定が難しいので諦める
		if( nOption == SBT_OWNERDRAW ){
			break;
		}
		// オーナードローではない場合で NULLの場合は空文字に置き換える
		// NULL を渡しても問題が無いのかどうか公式ドキュメントに記載されていない
		// NULL のままでも問題は発生しないようだが念の為に対策を追加
		if( pszText == nullptr ){
			static const wchar_t emptyStr[] = L"";
			pszText = emptyStr;
			textLen = 0;
		}
		LRESULT res = ::ApiWrap::StatusBar_GetTextLength( m_hwndStatusBar, nIndex );
		// 表示オペレーション値が変化する場合は SB_SETTEXT メッセージを発行
		if( HIWORD(res) != nOption ){
			break;
		}
		size_t prevTextLen = LOWORD(res);
		WCHAR prev[1024];
		// 設定済みの文字列長が長過ぎて取得できない場合は、SB_SETTEXT メッセージを発行
		if( prevTextLen >= int(std::size(prev)) ){
			break;
		}
		// 設定する文字列長パラメータが SIZE_MAX（引数のデフォルト値）な場合は文字列長を取得
		if( textLen == SIZE_MAX ){
			textLen = wcslen(pszText);
		}
		// 設定済みの文字列長と設定する文字列長が異なる場合は、SB_SETTEXT メッセージを発行
		if( prevTextLen != textLen ){
			break;
		}
		if( prevTextLen > 0 ){
			ApiWrap::StatusBar_GetText( m_hwndStatusBar, nIndex, prev );
			// 設定済みの文字列と設定する文字列を比較して異なる場合は、SB_SETTEXT メッセージを発行
			bDraw = wcscmp(prev, pszText) != 0;
		}
		else {
			// 設定する文字列長が0の場合は設定する文字列長が0より大きい場合のみ設定する（既に空文字なら空文字を設定する必要は無い為）
			bDraw = textLen > 0;
		}
	}while (false);
	if (bDraw) {
		ApiWrap::StatusBar_SetText(m_hwndStatusBar, nIndex | nOption, pszText);
	}
	return bDraw;
}

void CMainStatusBar::ShowCaretPosInfo(
	const POINT& ptCaret,
	std::wstring_view szCaretChar,
	std::wstring_view szCodeName,
	std::wstring_view szEolMode,
	bool bIsInsMode,
	double fZoomRatio,
	bool bClearStatus
)
{
	// ウィンドウ右上に書き出す
	if (const auto hwndStatusBar = m_hwndStatusBar;
		!hwndStatusBar)
	{
		const auto textLength = szCodeName.length() + szEolMode.length() + szCaretChar.length();
		const auto caretWidth = textLength < 15 ? 15 - textLength : 1;
		const auto hasCaretChar = !szCaretChar.empty();
		std::wstring buffer = std::format(
			L"{}({}){:>{}}{}{}",
			szCodeName,
			szEolMode,
			hasCaretChar ? L"[" : L" ",
			caretWidth,
			szCaretChar,
			hasCaretChar ? L"]" : L" "
		);

		// メッセージの右側文字列（「行:列」表示）
		if (const auto remainingLength = MENUBAR_MESSAGE_MAX_LEN - std::ssize(buffer);
			0 < remainingLength)
		{
			const auto rowCol = std::format(
				L"{}:{:<4}",	// 「列」は最小幅を指定して左寄せ（足りないときは右に伸びる）
				ptCaret.y,
				ptCaret.x
			);
			buffer += std::format(
				L"{:>{}}",	// 「行:列」を右詰で配置（足りないときは左詰になって右に伸びる）
				rowCol,
				remainingLength
			);
		}
		m_pOwner->PrintMenubarMessage(std::data(buffer));
	}
	// ステータスバーに状態を書き出す
	else
	{
		// L"%5d 行 %4d 桁"
		const auto szRowCol = strprintf(
			LS(STR_STATUS_ROW_COL),
			ptCaret.y,
			ptCaret.x
		);

		const auto szInsMode = bIsInsMode
			? LS(STR_INS_MODE_INS)	// "挿入"
			: LS(STR_INS_MODE_OVR);	// "上書"

		std::wstring szFontSize{};
		if (fZoomRatio < 5.0)
		{
			szFontSize = strprintf(LS(STR_STATUS_FONTZOOM_1), fZoomRatio);
		}
		else
		{
			szFontSize = strprintf(LS(STR_STATUS_FONTZOOM_0), fZoomRatio);
		}

		// SB_SETTEXT メッセージでステータスバーに文字列を設定する度に再描画が行われるのを防ぐ為に
		// 設定時にパートのRECTを取得し最後にまとめて再描画を行う
		HWND hWnd = GetStatusHwnd();
		RECT updatedRect = { 0 };
		auto setStatusText = [&](int nIndex, int nOption, const std::wstring_view text) {
			bool ret = SetStatusText(nIndex, nOption, text.data(), text.length());
			if (ret) {
				RECT partRect;
				ApiWrap::StatusBar_GetRect(hWnd, nIndex, &partRect);
				::UnionRect(&updatedRect, &updatedRect, &partRect);
			}
		};

		::SendMessageW(hWnd, WM_SETREDRAW, FALSE, 0);

		if (bClearStatus) {
			setStatusText(0, SBT_NOBORDERS, L"");
		}

		setStatusText(1, 0,             szRowCol);
		setStatusText(2, 0,             szEolMode);
		setStatusText(3, 0,             szCaretChar);
		setStatusText(4, 0,             szCodeName);
		setStatusText(5, SBT_OWNERDRAW, L"");
		setStatusText(6, 0,             szInsMode);
		setStatusText(7, 0,             szFontSize);
		::SendMessageW(hWnd, WM_SETREDRAW, TRUE, 0);

		InvalidateRect(hWnd, &updatedRect, TRUE);
		UpdateWindow(hWnd);
	}
}

void CMainStatusBar::ShowCommandDescription(
	EFunctionCode eFuncCode
)
{
	/* メニュー機能のテキストをセット */
	std::wstring buffer;

	/* 機能に対応するキー名の取得(複数) */
	const auto assignedKeys = CKeyBind::GetKeyStrList(
		static_cast<int>(eFuncCode)
	);

	for (const auto& key : assignedKeys) {
		buffer += key;
		buffer += L" , ";
	}

	if (!buffer.empty()) {
		buffer.resize(buffer.size() - 3); // 最後の " , " を削除
	}

	SetStatusText(0, SBT_NOBORDERS, buffer.c_str());
}

//! プログレスバーの表示/非表示を切り替える
void CMainStatusBar::ShowProgressBar(bool bShow) const {
	if (m_hwndStatusBar && m_hwndProgressBar) {
		// プログレスバーを表示するステータスバー上の領域を取得
		RECT rcProgressArea = {};
		ApiWrap::StatusBar_GetRect(m_hwndStatusBar, 0, &rcProgressArea);
		if (bShow) {
			::ShowWindow(m_hwndProgressBar, SW_SHOW);
		} else {
			::ShowWindow(m_hwndProgressBar, SW_HIDE);
		}
		// プログレスバー表示領域を再描画
		::InvalidateRect(m_hwndStatusBar, &rcProgressArea, TRUE);
		::UpdateWindow(m_hwndStatusBar);
	}
}

/*!
 * @brief ステータスバーのメッセージ配送
 *
 * @param[in] hWnd 宛先ウインドウのハンドル
 * @param[in] uMsg メッセージコード
 * @param[in, opt] wParam 第1パラメーター
 * @param[in, opt] lParam 第2パラメーター
 * @returns 処理結果 メッセージコードにより異なる
 */
LRESULT CMainStatusBar::DispatchEvent(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	switch (uMsg) {
// clang-format off
	HANDLE_MSG(hWnd, WM_SIZE,							OnSize);
	HANDLE_MSG(hWnd, WM_REFLECT_DRAWITEM,				OnDrawItem);
	HANDLE_MSG(hWnd, WM_REFLECT_NOTIFY,					OnNotify);
// clang-format on

	default:
		break;
	}

	// あとはデフォルトに任せる
	return Base::DispatchEvent(hWnd, uMsg, wParam, lParam);
}

/*!
 * @brief WM_DESTROYハンドラ
 *
 * WM_DESTROYはDestroyWindow関数によるウインドウ破棄中にポストされます。
 *
 * @param[in] hWnd 宛先ウインドウのハンドル
 *
 * @note このメッセージに戻り値はありません。
 */
void CMainStatusBar::OnDestroy(HWND hWnd)
{
	if (m_hwndProgressBar) {
		::DestroyWindow(m_hwndProgressBar);

		m_hwndProgressBar = nullptr;
	}

	Base::OnDestroy(hWnd);
}

/*!
 * @brief WM_SIZEハンドラ
 *
 * @param[in] hWnd 宛先ウインドウのハンドル
 * @param[in] status ステータスコード
 * @param[in] cx クライアント領域の変更後幅
 * @param[in] cy クライアント領域の変更後高さ
 *
 * @note このメッセージに戻り値はありません。
 *
 * @date 2000/05/12 genta 2カラム目に改行コードの表示を挿入
 * @date 2000/10/30 JEPRO 千万行も要らん
 * @date 2003/08/26 Moca CR0LF0廃止に従い、適当に調整
 * @date 2004/02/28 yasu 文字列を出力時の書式に合わせる
 * @date 2008/06/21	Uchi 文字コード枠を広げる
 */
void CMainStatusBar::OnSize(
	HWND hWnd,
	UINT state,
	int cx,
	int cy
)
{
	// 先にオリジナルの処理を実行させる
	FORWARD_WM_SIZE(hWnd, state, cx, cy, Base::DispatchEvent);

	if (cx < 1) return;

	// 正確な幅を計算するために、表示フォントを取得してhdcに選択させる。
	MemDcHolder hdc = ::CreateCompatibleDC(nullptr);
	SelectionHolder hFontOld{ hdc };

	if (const auto hFont = GetWindowFont(hWnd);
		hFont != nullptr)
	{
		hFontOld = ::SelectObject(hdc, hFont);
	}

	// 幅を変えた場合にはCEditView::ShowCaretPosInfo()での表示方法を見直す必要あり．
	// ※pszLabels[3]: ステータスバー文字コード表示領域は大きめにとっておく
	const std::array pszLabels = {
		L"",
		L"99999 行 9999 列",
		L"CRLF",
		L"AAAAAAAAAAAA",
		L"UTF-16 BOM付",
		L"REC",
		L"上書",
		L"9999 %"
	};
	constexpr auto partsNum = int(std::size(pszLabels));

	const auto cxEdge = GetSystemMetrics(SM_CXEDGE);
	const auto cxVScroll = GetSystemMetrics(SM_CXVSCROLL);
	const auto cxSizeFrame = GetSystemMetrics(SM_CXSIZEFRAME);
	const auto cxPartBorder = cxSizeFrame + cxEdge * 2; // 境界の幅

	std::array<int, std::size(pszLabels)> parts{};
	parts.back() = cx;
	if (state != SIZE_MAXIMIZED) {
		const auto cxSizeBox = cxVScroll + cxEdge; // サイズボックスの幅
		parts.back() -= cxSizeBox;
	}

	for (const auto i :
		std::views::iota(1, partsNum) | std::views::reverse)
	{
		const auto sz = GetTextExtentPoint32W(hdc, pszLabels[i]);
		parts[i - 1] = parts[i] - (sz.cx + cxPartBorder);
	}

	apiwrap::StatusBar_SetParts(hWnd, parts);

	if (hFontOld != nullptr)
	{
		hFontOld = nullptr;
	}

	hdc = nullptr;
}

/*!
 * @brief WM_DRAWITEMハンドラ
 *
 * @param[in] hWnd 宛先ウインドウのハンドル
 * @param[in] lpdis 描画情報
 *
 * @note このメッセージに戻り値はありません。
 *
 * @date 2003/08/26 Moca 上下中央位置に作画
 */
void CMainStatusBar::OnDrawItem(
	HWND hWnd,
	const DRAWITEMSTRUCT* lpdis
) const
{
	if (5 == lpdis->itemID) { // 2003.08.26 Moca idがずれて作画されなかった
		const auto hDC = lpdis->hDC;
		const CMyRect rcItem{ lpdis->rcItem };

		FontHolder hFontBold = nullptr;
		SelectionHolder hFont_Old{ hDC };

		int	nColor;
		if (m_pShareData->m_sFlags.m_bRecordingKeyMacro	&&
			m_pShareData->m_sFlags.m_hwndRecordingKeyMacro == m_pOwner->GetHwnd())
		{
			nColor = COLOR_BTNTEXT;

			const auto hFont = GetWindowFont(hWnd);

			LOGFONT lf{};
			::GetObjectW(hFont, sizeof(LOGFONT), &lf);

			hFontBold = ::CreateFontIndirectW(&lf);

			hFont_Old = ::SelectObject(hDC, hFontBold);

		}
		else
		{
			nColor = COLOR_3DSHADOW;
		}

		::SetTextColor(hDC, ::GetSysColor(nColor));
		::SetBkMode(hDC, TRANSPARENT);

		// 上下中央位置に作画
		TEXTMETRIC tm;
		::GetTextMetricsW( hDC, &tm );
		const auto y = (rcItem.Height() - tm.tmHeight + 1) / 2 + rcItem.top;

		::TextOutW(hDC, rcItem.left, y, PSZ_ARGS(L"REC"));
	}
}

/*!
 * @brief WM_NOTIFYハンドラ
 *
 * @param[in] hWnd 宛先ウインドウのハンドル
 * @param[in] idFrom 送信元コントロールのID
 * @param[in] pNMHDR 通知ヘッダー構造体へのポインタ
 * @returns 処理結果 通知コードにより異なる
 */
LRESULT	CMainStatusBar::OnNotify(
	HWND hWnd,
	int idFrom,
	NMHDR* pNMHDR
)
{
	UNREFERENCED_PARAMETER(idFrom);

	auto mp = LPNMMOUSE(pNMHDR);

	if (NM_DBLCLK == pNMHDR->code) {
		switch (mp->dwItemSpec) {
		case 1:	//	桁位置→行番号ジャンプ
			ExecEditorCommand(F_JUMP_DIALOG);
			break;

		case 3:	//	文字コード→各種コード
			ShowCodeBox();
			break;

		case 4:	//	文字コードセット→文字コードセット指定
			ExecEditorCommand(F_CHG_CHARSET);
			break;

		case 5:	//	マクロの記録開始・終了
			ExecEditorCommand(F_RECKEYMACRO);
			break;

		case 6:	//	上書き/挿入
			ExecEditorCommand(F_CHGMOD_INS);
			break;

		default:
			break;
		}
	}
	else if (NM_RCLICK == pNMHDR->code &&
		2 == mp->dwItemSpec) //	入力改行モード
	{
		auto& cMenuDrawer = m_pOwner->GetMenuDrawer();
		cMenuDrawer.ResetContents();
		HMENU hMenuPopUp = ::CreatePopupMenu();
		cMenuDrawer.MyAppendMenu( hMenuPopUp, MF_BYPOSITION | MF_STRING, F_CHGMOD_EOL_CRLF, LS( F_CHGMOD_EOL_CRLF ), L"C" ); // 入力改行コード指定(CRLF)
		cMenuDrawer.MyAppendMenu( hMenuPopUp, MF_BYPOSITION | MF_STRING, F_CHGMOD_EOL_LF, LS( F_CHGMOD_EOL_LF ), L"L" ); // 入力改行コード指定(LF)
		cMenuDrawer.MyAppendMenu( hMenuPopUp, MF_BYPOSITION | MF_STRING, F_CHGMOD_EOL_CR, LS( F_CHGMOD_EOL_CR ), L"R" ); // 入力改行コード指定(CR)

		// 拡張EOLが有効の時だけ表示
		if( GetDllShareData().m_Common.m_sEdit.m_bEnableExtEol ){
			cMenuDrawer.MyAppendMenu( hMenuPopUp, MF_BYPOSITION | MF_STRING, F_CHGMOD_EOL_NEL, LS(STR_EDITWND_MENU_NEL), L"", TRUE, -2 ); // 入力改行コード指定(NEL)
			cMenuDrawer.MyAppendMenu( hMenuPopUp, MF_BYPOSITION | MF_STRING, F_CHGMOD_EOL_LS, LS(STR_EDITWND_MENU_LS), L"", TRUE, -2 ); // 入力改行コード指定(LS)
			cMenuDrawer.MyAppendMenu( hMenuPopUp, MF_BYPOSITION | MF_STRING, F_CHGMOD_EOL_PS, LS(STR_EDITWND_MENU_PS), L"", TRUE, -2 ); // 入力改行コード指定(PS)
		}

		using MenuHolder = cxx::ResourceHolder<&::DestroyMenu>;

		// メニューハンドルをスマートポインターに入れる
		MenuHolder menuHolder{ hMenuPopUp };

		//	mp->ptはステータスバー内部の座標なので，スクリーン座標への変換が必要
		POINT po{ mp->pt };
		::ClientToScreen(hWnd, &po);

		const auto nId = m_pOwner->TrackPopupMenu(
			hMenuPopUp,
			TPM_CENTERALIGN
			| TPM_BOTTOMALIGN
			| TPM_RETURNCMD
			| TPM_LEFTBUTTON
			,
			po.x,
			po.y,
			m_pOwner->GetHwnd()
		);

		ExecEditorCommand(nId);
	}

	return 0L;
}
