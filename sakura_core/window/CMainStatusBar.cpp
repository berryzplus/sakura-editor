/*! @file */
/*
	Copyright (C) 2018-2022, Sakura Editor Organization

	SPDX-License-Identifier: Zlib
*/
#include "StdAfx.h"
#include "CMainStatusBar.h"
#include "window/CEditWnd.h"
#include "CEditApp.h"
#include "apiwrap/CommonControl.h"
#include "apiwrap/DarkMode.h"

#include "charset/CCodeFactory.h"

#include "sakura_rc.h"

#include "CSelectLang.h"

void ShowCodeBox(
	HWND hWnd
)
{
	// 変換対象コードのリスト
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

	// -- -- -- -- キャレット位置の文字情報 -> szCaretChar -- -- -- -- //
	//
	if (!pLine) return;

	// 指定された桁に対応する行のデータ内の位置を調べる
	const auto& view = GetActiveView();
	const auto nIdx = view.LineColumnToIndex( pcLayout, layoutPos.x );
	if (nLineLen <= nIdx ||
		nLineLen - (pcLayout->GetLayoutEol().GetLen()?1:0) <= nIdx)
	{
		return;
	}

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
	std::wstring charAsCodePoint(32, L'\0');
	const auto utf16le = CCodeFactory::CreateCodeBase(CODE_UNICODE);
	if (const auto ret = utf16le->UnicodeToHex(&pLine[nIdx], nLineLen - nIdx, charAsCodePoint.data(), &sStatusbar);
		ret != RESULT_COMPLETE)
	{
		// うまくコードが取れなかった
		charAsCodePoint = L"-";
	}

	sStatusbar.m_bDispSPCodepoint = false;

	std::map<ECodeType, std::wstring> charAsCodes{};
	for (const auto& i : targetCodes) {
		charAsCodes[i].resize(32, L'\0');
		const auto pCode = CCodeFactory::CreateCodeBase(i);
		if (const auto ret = pCode->UnicodeToHex( &pLine[nIdx], nLineLen - nIdx, charAsCodes[i].data(), &sStatusbar);
			ret != RESULT_COMPLETE)
		{
			// うまくコードが取れなかった
			charAsCodes[i] = L"-";
		}
		else {
			auto& code = charAsCodes[i];
			code.resize(::wcsnlen(code.c_str(), 32));
		}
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
	MessageBoxS(
		msg,
		MB_OK,
		hWnd
	);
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
/* static */ std::wstring CMainStatusBar::UnicodeToHex(ECodeType eCodeType, std::wstring_view wide, const CommonSetting_Statusbar& sStatusBar)
{
	// 出力先バッファを確保する
	std::wstring buffer(32, L'\0');

	// Hex変換
	if (CCodeFactory::CreateCodeBase(eCodeType)->UnicodeToHex(std::data(wide), int(std::size(wide)), std::data(buffer), &sStatusBar) != RESULT_COMPLETE) {
		// 変換に失敗したらUNICODEで変換する
		CCodeFactory::CreateCodeBase(CODE_UTF16BE)->UnicodeToHex(std::data(wide), int(std::size(wide)), std::data(buffer), &sStatusBar);
	}

	// 出力先バッファのサイズを調整する
	buffer.resize(::wcsnlen(buffer.c_str(), std::size(buffer)));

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
	if (m_hwndStatusBar)return;

	/* ステータスバー */
	m_hwndStatusBar = ::CreateWindowEx(
		WS_EX_RIGHT | WS_EX_COMPOSITED,
		STATUSCLASSNAME,
		nullptr,
		WS_CHILD/* | WS_VISIBLE*/ | SBARS_SIZEGRIP,	// 2007.03.08 ryoji WS_VISIBLE 除去
		0, 0, 0, 0, // X, Y, nWidth, nHeight
		m_pOwner->GetHwnd(),
		(HMENU)IDW_STATUSBAR,
		CEditApp::getInstance()->GetAppInstance(),
		nullptr
	);

	AttachWnd(m_hwndStatusBar);

	DarkMode::setStatusBarCtrlSubclass(m_hwndStatusBar);

	/* プログレスバー */
	m_hwndProgressBar = ::CreateWindowEx(
		WS_EX_TOOLWINDOW,
		PROGRESS_CLASS,
		nullptr,
		WS_CHILD /*|  WS_VISIBLE*/,
		3,
		5,
		150,
		13,
		m_hwndStatusBar,
		nullptr,
		CEditApp::getInstance()->GetAppInstance(),
		nullptr
	);

	DarkMode::setProgressBarCtrlSubclass(m_hwndProgressBar);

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

LRESULT CMainStatusBar::DispatchEvent(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	switch (uMsg) {
// clang-format off
	HANDLE_MSG(hWnd, WM_REFLECT_DRAWITEM,				OnDrawItem);
	HANDLE_MSG(hWnd, WM_REFLECT_NOTIFY,					OnNotify);
	HANDLE_MSG(hWnd, WM_REFLECT_MENUSELECT,				OnMenuSelect);
// clang-format on

	default:
		break;
	}

	return Base::DispatchEvent(hWnd, uMsg, wParam, lParam);
}

void CMainStatusBar::OnDestroy(HWND hWnd)
{
	if (m_hwndProgressBar) {
		::DestroyWindow(m_hwndProgressBar);

		m_hwndProgressBar = nullptr;
	}

	Base::OnDestroy(hWnd);

	m_hwndStatusBar = nullptr;
}

void CMainStatusBar::OnDrawItem(HWND hWnd, const DRAWITEMSTRUCT* lpdis)
{
	if (5 == lpdis->itemID) { // 2003.08.26 Moca idがずれて作画されなかった
		using FontHolder = cxx::ResourceHolder<&::DeleteObject, HFONT>;
		using SelectionHolder = cxx::ResourceHolder<&::SelectObject>;

		const auto hDC = lpdis->hDC;
		const CMyRect rcItem{ lpdis->rcItem };

		FontHolder hFontBold = nullptr;
		SelectionHolder hFont_Old{ hDC };

		int	nColor;
		if (m_pShareData->m_sFlags.m_bRecordingKeyMacro	&&
			m_pShareData->m_sFlags.m_hwndRecordingKeyMacro == GetEditWnd().GetHwnd())
		{
			nColor = COLOR_BTNTEXT;

			const auto hFont = GetWindowFont(hWnd);

			LOGFONT lf{};
			::GetObjectW(hFont, sizeof(LOGFONT), &lf);

			hFontBold = ::CreateFontIndirectW(&lf);

			hFont_Old = ::SelectObject(hDC, hFontBold);

		}else{
			nColor = COLOR_3DSHADOW;
		}

		::SetTextColor(hDC, ::GetSysColor(nColor));
		::SetBkMode(hDC, TRANSPARENT);

		// 2003.08.26 Moca 上下中央位置に作画
		TEXTMETRIC tm;
		::GetTextMetricsW( hDC, &tm );
		const auto y = ( rcItem.Height() - tm.tmHeight + 1) / 2 + rcItem.top;

		::TextOutW(hDC, rcItem.left, y, PSZ_ARGS(L"REC"));
	}
}

LRESULT	CMainStatusBar::OnNotify(HWND hWnd, int idFrom, NMHDR* pNMHDR)
{
	auto mp = LPNMMOUSE(pNMHDR);

	if (NM_DBLCLK == pNMHDR->code) {
		switch (mp->dwItemSpec) {
		case 1:	//	桁位置→行番号ジャンプ
			GetDocument()->HandleCommand( F_JUMP_DIALOG );
			break;
		case 3:	//	文字コード→各種コード
			ShowCodeBox( GetEditWnd().GetHwnd() );
			break;
		case 4:	//	文字コードセット→文字コードセット指定
			GetDocument()->HandleCommand( F_CHG_CHARSET );
			break;
		case 5:	//	マクロの記録開始・終了
			GetDocument()->HandleCommand( F_RECKEYMACRO );
			break;
		case 6:	//	上書き/挿入
			GetDocument()->HandleCommand( F_CHGMOD_INS );
			break;
		default:
			break;
		}
	}
	else if (NM_RCLICK == pNMHDR->code &&
		2 == mp->dwItemSpec) //	入力改行モード
	{
		auto& cMenuDrawer = GetEditWnd().GetMenuDrawer();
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

		const auto nId = GetEditWnd().TrackPopupMenu(
			hMenuPopUp,
			TPM_CENTERALIGN
			| TPM_BOTTOMALIGN
			| TPM_RETURNCMD
			| TPM_LEFTBUTTON
			,
			po.x,
			po.y,
			GetEditWnd().GetHwnd()
		);

		EEolType nEOLCode;
		switch(nId){
		case F_CHGMOD_EOL_CRLF:	nEOLCode = EEolType::cr_and_lf; break;
		case F_CHGMOD_EOL_CR:	nEOLCode = EEolType::carriage_return; break;
		case F_CHGMOD_EOL_LF:	nEOLCode = EEolType::line_feed; break;
		case F_CHGMOD_EOL_NEL:	nEOLCode = EEolType::next_line; break;
		case F_CHGMOD_EOL_PS:	nEOLCode = EEolType::paragraph_separator; break;
		case F_CHGMOD_EOL_LS:	nEOLCode = EEolType::line_separator; break;
		default:
			nEOLCode = EEolType::none;
		}
		if( !CEol::IsNone( nEOLCode ) ){
			GetActiveView().GetCommander().HandleCommand( F_CHGMOD_EOL, true, static_cast<LPARAM>(nEOLCode), 0, 0, 0 );
		}
	}

	return 0L;
}

void CMainStatusBar::OnMenuSelect(HWND hWnd, HMENU hMenu, int item, HMENU hMenuPopup, UINT flags)
{
	UNREFERENCED_PARAMETER(hWnd);
	UNREFERENCED_PARAMETER(hMenu);
	UNREFERENCED_PARAMETER(hMenuPopup);
	UNREFERENCED_PARAMETER(flags);

	/* メニュー機能のテキストをセット */
	CNativeW	cmemWork;

	/* 機能に対応するキー名の取得(複数) */
	CNativeW**	ppcAssignedKeyList;
	int			nAssignedKeyNum;
	int			j;
	nAssignedKeyNum = CKeyBind::GetKeyStrList(
		G_AppInstance(),
		m_pShareData->m_Common.m_sKeyBind.m_nKeyNameArrNum,
		(KEYDATA*)m_pShareData->m_Common.m_sKeyBind.m_pKeyNameArr,
		&ppcAssignedKeyList,
		item
	);
	if( 0 < nAssignedKeyNum ){
		for( j = 0; j < nAssignedKeyNum; ++j ){
			if( j > 0 ){
				cmemWork.AppendString(L" , ");
			}
			cmemWork.AppendNativeData( *ppcAssignedKeyList[j] );
			delete ppcAssignedKeyList[j];
		}
		delete [] ppcAssignedKeyList;
	}

	const WCHAR* pszItemStr = cmemWork.GetStringPtr();

	SetStatusText(0, SBT_NOBORDERS, pszItemStr);
}

