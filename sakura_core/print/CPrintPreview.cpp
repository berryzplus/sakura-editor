/*!	@file
	@brief 印刷プレビュー管理クラス

	@author YAZAKI
	@date 2002/1/11 新規作成
*/
/*
	Copyright (C) 2001, Stonee, jepro, genta
	Copyright (C) 2002, YAZAKI, aroka, MIK, genta
	Copyright (C) 2003, genta, かろと, おきた, KEITA
	Copyright (C) 2005, D.S.Koba
	Copyright (C) 2006, ryoji, Moca
	Copyright (C) 2008, nasukoji
	Copyright (C) 2012, ossan (ossan@ongs.net)
	Copyright (C) 2013, Uchi
	Copyright (C) 2018-2026, Sakura Editor Organization

	SPDX-License-Identifier: Zlib
*/

#include "StdAfx.h"
#include "print/CPrintPreview.h"

#include "apiwrap/StdApi.h"
#include "apiwrap/StdControl.h"
#include "apiwrap/DarkMode.h"
#include "config/app_constants.h"
#include "doc/layout/CLayout.h"
#include "dlg/CDlgCancel.h"
#include "dlg/CDlgInput1.h"
#include "env/CSakuraEnvironment.h"
#include "uiparts/HandCursor.h"
#include "uiparts/CGraphics.h"
#include "util/window.h"
#include "util/shell.h"
#include "view/colors/CColorStrategy.h"
#include "window/CEditWnd.h"

#include "CSelectLang.h"

#define MIN_PREVIEW_ZOOM 10
#define MAX_PREVIEW_ZOOM 400

#define		LINE_RANGE_X	48		/* 水平方向の１回のスクロール幅 */
#define		LINE_RANGE_Y	24		/* 垂直方向の１回のスクロール幅 */

#define		PAGE_RANGE_X	160		/* 水平方向の１回のページスクロール幅 */
#define		PAGE_RANGE_Y	160		/* 垂直方向の１回のページスクロール幅 */

CPrint CPrintPreview::m_cPrint;		//!< 現在のプリンター情報 2003.05.02 かろと

/*!
 * @brief 印刷プレビューバーのハンドルを取得する
 */
/* static */ HWND CPrintPreview::GetPrintPreviewBarHANDLE()
{
	const auto& pThis = GetEditWnd().m_pPrintPreview;
	if (!pThis) return nullptr;
	return pThis->m_hwndPrintPreviewBar;
}

/*!
 * @brief 印刷プレビューバーのダイアログプロシージャ
 *
 * 単純転送なので、あえてワンオフ実装にしている。
 *
 * @param hWndDlg [in] 宛先ウィンドウのハンドル
 * @param uMsg [in] メッセージコード
 * @param wParam [in, opt] 第1パラメーター
 * @param lParam [in, opt] 第2パラメーター
 *
 * @retval 0以外 メッセージは処理済み。システムはDWLP_MSGRESULTを参照する。
 * @retval 0     メッセージは未処理。システムに処理させる。
 *
 * @sa SetDlgMsgResult
 */
/* static */ INT_PTR CALLBACK CPrintPreview::PrintPreviewBar_DlgProc(
	HWND hWndDlg,
	UINT uMsg,
	WPARAM wParam,
	LPARAM lParam
)
{
	// WM_INITDIALOGは初期表示。
	if (WM_INITDIALOG == uMsg)
	{
		// 他ダイアログと同じフォントを適用する
		UpdateDialogFont(hWndDlg);

		// なめらかチェックを入れる
		apiwrap::EnableDlgItem(hWndDlg, IDC_CHECK_ANTIALIAS, true);

		return TRUE;	// システムが設定したフォーカスを受け入れる
	}

	// WM_COMMANDは転送する
	if (WM_COMMAND == uMsg)
	{
		const auto& cEditWnd = GetEditWnd();
		const auto& pThis = cEditWnd.m_pPrintPreview;
		const auto hEditWnd = cEditWnd.GetHwnd();
		FORWARD_WM_COMMAND(hEditWnd, LOWORD(wParam), lParam, HIWORD(wParam), pThis->DispatchEvent);

		// WM_COMMAND に戻り値はない

		return TRUE;
	}

	// 処理結果を返す。0以外ならシステムはDWLP_MSGRESULTを参照する。
	return FALSE;
}

/*! コンストラクタ
	印刷プレビューを表示するために必要な情報を初期化、領域確保。
	コントロールも作成する。
*/
CPrintPreview::CPrintPreview(CEditWnd* pParentWnd)
	: m_pParentWnd(pParentWnd)
{
}

CPrintPreview::~CPrintPreview()
{
	const auto hWnd = GetEditWnd().GetHwnd();

	// 編集ウィンドウをカスタマイズを解除する
	DetachWnd(hWnd);

	/* 印刷用のレイアウト情報の削除 */
	m_pLayoutMgr_Print = nullptr;	//解放する
	
	/* フォント幅キャッシュを編集モードに戻す */
	SelectCharWidthCache( CWM_FONT_EDIT, CWM_CACHE_NEUTRAL );

	// 2006.08.17 Moca CompatDC削除。CEditWndから移設
	// 再描画用メモリBMP
	if( m_hbmpCompatBMP != nullptr ){
		// 再描画用メモリBMP(OLD)
		::SelectObject( m_hdcCompatDC, m_hbmpCompatBMPOld );
		::DeleteObject( m_hbmpCompatBMP );
	}

	// 再描画用コンパチブルDC
	if( m_hdcCompatDC != nullptr ){
		::DeleteDC( m_hdcCompatDC );
	}
}

/*!
 * @brief 指定したウィンドウをこのクラスに紐付ける
 *
 * @param[in] hWnd ウィンドウのハンドル
 *
 * @returns 処理結果
 * @retval true  サブクラス化に成功した
 * @retval false サブクラス化に失敗した
 */
bool CPrintPreview::AttachWnd(HWND hWnd)
{
	// 編集ウィンドウをカスタマイズする
	Base::AttachWnd(hWnd);

	// ポップアップウィンドウ（モードレスダイアログ）を隠す
	ShowOwnedPopups(hWnd, FALSE);

	// 子ウィンドウのリストを取得する
	auto vChildren = m_pParentWnd->GetChildWndHANDLES();

	// 子ウィンドウを非表示にする
	std::ranges::for_each(vChildren, [](HWND hwnd) {
			if (hwnd) ::ShowWindow(hwnd, SW_HIDE);
		});

	using MenuHolder = cxx::ResourceHolder<&::DestroyMenu>;

	// メニューハンドルをスマートポインターに入れる
	const auto hMenu = ::GetMenu(hWnd);
	MenuHolder menuHolder{ hMenu };

	// 編集ウィンドウからメニューを削除する
	SetMenu(hWnd, nullptr);

	CMyRect rc;
	::GetClientRect(hWnd, &rc);

	const auto cx = rc.Width();
	const auto cy = rc.Height();

	const auto hInstance = m_pParentWnd->GetAppInstance();

	/* 印刷プレビュー コントロール 作成 */
	/* 印刷プレビュー 操作バー */
	m_hwndPrintPreviewBar = ::CreateDialogParam(
		CSelectLang::getLangRsrcInstance(),		// handle to application instance
		MAKEINTRESOURCE(IDD_PRINTPREVIEWBAR),	// identifies dialog box template name
		hWnd,									// handle to owner window
		CPrintPreview::PrintPreviewBar_DlgProc,	// pointer to dialog box procedure
		0L
	);

	{
		// 印刷プレビューバー高さ -> m_nPreviewBarHeight
		CMyRect rcDlg{};
		::GetWindowRect( m_hwndPrintPreviewBar, &rcDlg);
		m_nPreviewBarHeight = rcDlg.Height();
	}

	const auto cxVScroll = GetSystemMetrics(SM_CXVSCROLL);
	const auto cyHScroll = GetSystemMetrics(SM_CYHSCROLL);

	/* 縦スクロールバーの作成 */
	m_hwndVScrollBar = ::CreateWindowExW(
		0L,								/* no extended styles			*/
		WC_SCROLLBAR,					/* scroll bar control class		*/
		nullptr,						/* text for window title bar	*/
		WS_CHILD | SBS_VERT,			/* scroll bar styles			*/
		cx - cxVScroll,					/* horizontal position			*/
		m_nPreviewBarHeight,			/* vertical position			*/
		cxVScroll,						/* width of the scroll bar		*/
		cy - m_nPreviewBarHeight,		/* default height				*/
		hWnd,							/* handle of main window		*/
		HMENU(size_t(IDW_VSCROLL)),		/* no menu for a scroll bar		*/
		hInstance,						/* instance owning this window	*/
		LPVOID(nullptr)					/* pointer not needed			*/
	);

	/* 横スクロールバーの作成 */
	m_hwndHScrollBar = ::CreateWindowEx(
		0L,									/* no extended styles			*/
		WC_SCROLLBAR,						/* scroll bar control class		*/
		nullptr,							/* text for window title bar	*/
		WS_CHILD | SBS_HORZ,				/* scroll bar styles			*/
		0,									/* horizontal position			*/
		cy - cyHScroll,						/* vertical position			*/
		cx - cxVScroll,						/* width of the scroll bar		*/
		cyHScroll,							/* default height				*/
		hWnd,								/* handle of main window		*/
		HMENU(size_t(IDW_HSCROLL)),			/* no menu for a scroll bar		*/
		hInstance,							/* instance owning this window	*/
		LPVOID(nullptr)						/* pointer not needed			*/
	);

	/* サイズボックスの作成 */
	m_hwndSizeBox = ::CreateWindowEx(
		WS_EX_CONTROLPARENT/*0L*/, 							/* no extended styles			*/
		WC_SCROLLBAR,										/* scroll bar control class		*/
		nullptr,											/* text for window title bar	*/
		WS_CHILD | WS_VISIBLE | SBS_SIZEBOX | SBS_SIZEGRIP, /* scroll bar styles			*/
		cx - cxVScroll,										/* horizontal position			*/
		cy - cyHScroll,										/* vertical position			*/
		cxVScroll,											/* width of the scroll bar		*/
		cyHScroll,											/* default height				*/
		hWnd, 												/* handle of main window		*/
		HMENU(size_t(IDW_SIZEBOX)),							/* no menu for a scroll bar 	*/
		hInstance,											/* instance owning this window	*/
		LPVOID(nullptr) 									/* pointer not needed			*/
	);

	DarkMode::setDarkWndSafe(m_hwndPrintPreviewBar);
	DarkMode::setChildCtrlsTheme(hWnd);

	DrawMenuBar(hWnd);

	::SetWindowPos(m_hwndPrintPreviewBar, nullptr, 0, 0, cx, m_nPreviewBarHeight, SWP_NOZORDER | SWP_SHOWWINDOW | SWP_DRAWFRAME | SWP_NOREPOSITION);

	InitPreviewScrollBar(cx, cy);

	// 再描画用コンパチブルDC
	WindowDcHolder hdc{ hWnd };
	hdc = ::GetDC( m_pParentWnd->GetHwnd() );
	m_hdcCompatDC = ::CreateCompatibleDC( hdc );
	hdc = nullptr;

	// 現在の印刷設定
	auto& printSettings = GetDllShareData().m_PrintSettingArr;
	const auto& typeConfig = GetDocument()->m_cDocType.GetDocumentAttribute();
	SetPrintSetting(
		&printSettings[typeConfig.m_nCurrentPrintSetting]
	);

	// 現在のデフォルトプリンターの情報を取得する
	if (const auto bRes = GetDefaultPrinterInfo();
		!bRes)
	{
		// L"印刷プレビューを実行する前に、プリンターをインストールしてください。\n"
		TopInfoMessage( hWnd, LS(STR_ERR_DLGEDITWND14) );
		return false;
	}

	// 印刷設定の反映
	OnChangePrintSetting();

	return true;
}

/*!
 * @brief サブクラスを解除する
 *
 * @param[in] hWnd ウィンドウのハンドル
 *
 * @returns 処理結果
 * @retval true  サブクラス解除に成功した
 * @retval false サブクラス解除に失敗した
 */
bool CPrintPreview::DetachWnd(HWND hWnd) noexcept
{
	// 編集ウィンドウをカスタマイズを解除する
	Base::DetachWnd(hWnd);

	/* 印刷プレビュー 操作バー 削除 */
	if ( m_hwndPrintPreviewBar ){
		::DestroyWindow( m_hwndPrintPreviewBar );
		m_hwndPrintPreviewBar = nullptr;
	}

	/* 印刷プレビュー 垂直スクロールバーウィンドウ 削除 */
	if( m_hwndVScrollBar ){
		::DestroyWindow( m_hwndVScrollBar );
		m_hwndVScrollBar = nullptr;
	}

	/* 印刷プレビュー 水平スクロールバーウィンドウ 削除 */
	if( m_hwndHScrollBar ){
		::DestroyWindow( m_hwndHScrollBar );
		m_hwndHScrollBar = nullptr;
	}

	/* 印刷プレビュー サイズボックスウィンドウ 削除 */
	if ( m_hwndSizeBox ){
		::DestroyWindow( m_hwndSizeBox );
		m_hwndSizeBox = nullptr;
	}

	// 子ウィンドウのリストを取得する
	auto vChildren = m_pParentWnd->GetChildWndHANDLES();

	// 子ウィンドウを再表示する
	std::ranges::for_each(vChildren, [](HWND hwnd) {
			if (hwnd) ::ShowWindow(hwnd, SW_SHOW);
		});

	// メニューを動的に再作成する
	m_pParentWnd->LayoutMainMenu();

	// ポップアップウィンドウ（モードレスダイアログ）を戻す
	ShowOwnedPopups(hWnd, TRUE);

	SetFocus(hWnd);

	return true;
}

/*!
 * @brief 印刷プレビュー中の編集ウインドウのメッセージ配送
 *
 * @param hWnd [in] 宛先ウインドウのハンドル
 * @param uMsg [in] メッセージコード
 * @param wParam [in, opt] 第1パラメーター
 * @param lParam [in, opt] 第2パラメーター
 * @returns 処理結果 メッセージコードにより異なる
 */
LRESULT CPrintPreview::DispatchEvent(
	HWND hWnd,
	UINT uMsg,
	WPARAM wParam,
	LPARAM lParam
)
{
	switch (uMsg) {
// clang-format off
	HANDLE_MSG(hWnd, WM_SIZE,							OnSize);
	HANDLE_MSG(hWnd, WM_COMMAND,						OnCommand);
	HANDLE_MSG(hWnd, WM_MOUSEMOVE,						OnMouseMove);
// clang-format on

	case WM_SETFOCUS:
		/* 印刷プレビュー 操作バーにフォーカスを当てる */
		::SetFocus( m_hwndPrintPreviewBar );
		return 0L;

	case WM_PAINT:
		if (PAINTSTRUCT	ps;
			::BeginPaint(hWnd, &ps))
		{
			OnPaint(hWnd, ps);
			::EndPaint(hWnd, &ps);
		}
		return 0L;

	case WM_SYSCOMMAND:
		if (wParam == SC_CLOSE) {
			// 印刷プレビューを閉じる
			ExecEditorCommand(F_PRINT_PREVIEW);

			return 0L;
		}
		break;

	case WM_HSCROLL:
		return OnHScroll( wParam, lParam );

	case WM_VSCROLL:
		return OnVScroll( wParam, lParam );

	case WM_MOUSEWHEEL:
	{
		int nScrollCode;
		if (const auto zDelta = short(HIWORD(wParam)) ;	// wheel rotation
			0 < zDelta)
		{
			nScrollCode = SB_LINEUP;
		}
		else
		{
			nScrollCode = SB_LINEDOWN;
		}

		FORWARD_WM_VSCROLL(hWnd, m_hwndVScrollBar, nScrollCode, 0, DispatchEvent);

		return 0;
	}

	case MYWM_CHANGESETTING:
		if (const auto select = e_PM_CHANGESETTING_SELECT(lParam);
			PM_PRINTSETTING == select)
		{
			OnChangeSetting();
			return 0L;
		}
		break;

	case MYWM_SAVEEDITSTATE:
		// 一時的に設定を戻す
		SelectCharWidthCache( CWM_FONT_EDIT, CWM_CACHE_NEUTRAL );

		// 編集ウィンドウに処理させる
		Base::DispatchEvent( hWnd, MYWM_SAVEEDITSTATE, wParam, lParam );

		// 設定を戻す
		SelectCharWidthCache( CWM_FONT_PRINT, CWM_CACHE_LOCAL );
		return 0L;

	default:
		break;
	}

	// あとはデフォルトに任せる
	return Base::DispatchEvent(hWnd, uMsg, wParam, lParam);
}

/*!
 * @brief WM_PAINTハンドラ
 *
 * 印刷プレビュー中の描画処理
 *
 * 印刷プレビュー時の、WM_PAINTを処理
 *
 * @date 2007.02.11 Moca プレビューを滑らかにする機能．
 *   拡大描画してから縮小することでアンチエイリアス効果を出す．
 */
void CPrintPreview::OnPaint(
	HWND			hWnd,	//<![in] handle of window
	PAINTSTRUCT&	ps		//<![in] paint struct
)
{
	const auto hwnd = hWnd;

	HDC				hdcOld = ps.hdc;
	HDC				hdc = m_hdcCompatDC;	//	親ウィンドウのComatibleDCに描く

	/* 印刷プレビュー 操作バー */
	
	// BMPはあとで縮小コピーするので拡大して作画する必要あり

	// クライアント領域全体をグレーで塗りつぶす
	{
		RECT bmpRc;
		::GetClientRect( hwnd, &bmpRc );
		bmpRc.right  = (bmpRc.right  * m_nbmpCompatScale) / COMPAT_BMP_BASE;
		bmpRc.bottom = (bmpRc.bottom * m_nbmpCompatScale) / COMPAT_BMP_BASE;
		::MyFillRect( hdc, bmpRc, (HBRUSH)::GetStockObject( GRAY_BRUSH ) );
	}

	// プリンター情報の表示 -> IDD_PRINTPREVIEWBAR右上のSTATICへ
	StaticString<1024> szText{};
	ApiWrap::DlgItem_SetText(
		m_hwndPrintPreviewBar,
		IDC_STATIC_PRNDEV,
		m_pPrintSetting->m_mdmDevMode.m_szPrinterDeviceName
	);

	// 要素情報の表示 -> IDD_PRINTPREVIEWBAR右下のSTATICへ
	StaticString<256> szPaperName{};
	CPrint::GetPaperName( m_pPrintSetting->m_mdmDevMode.dmPaperSize , szPaperName );
	auto_sprintf_s(
		szText,
		L"%s  %s",
		szPaperName,
		(m_pPrintSetting->m_mdmDevMode.dmOrientation & DMORIENT_LANDSCAPE) ? LS(STR_ERR_DLGPRNPRVW1) : LS(STR_ERR_DLGPRNPRVW2)
	);
	ApiWrap::DlgItem_SetText( m_hwndPrintPreviewBar, IDC_STATIC_PAPER, szText );

	// バックグラウンド モードを変更
	::SetBkMode( hdc, TRANSPARENT );

	// -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- //
	//                        マッピング                           //
	// -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- //
	// マッピングモードの変更
	int nMapModeOld =
	::SetMapMode( hdc, MM_LOMETRIC );
	::SetMapMode( hdc, MM_ANISOTROPIC );

	// 出力倍率の変更
	SIZE sz{};
	::GetWindowExtEx( hdc, &sz );

	// 作画時は、 COMPAT_BMP_SCALE/COMPAT_BMP_BASE倍の座標 (SetWindowExtExは逆なので反対になる)
	const auto nCx = ::MulDiv(sz.cx, 100 * COMPAT_BMP_BASE, m_nPreview_Zoom* m_nbmpCompatScale);
	const auto nCy = ::MulDiv(sz.cy, 100 * COMPAT_BMP_BASE, m_nPreview_Zoom* m_nbmpCompatScale);
	::SetWindowExtEx( hdc, nCx, nCy, &sz );

	// -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- //
	//                         フォント                            //
	// -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- //
	// フォント作成
	CreateFonts( hdc );
	// 印刷用半角フォントに設定し、以前のフォントを保持
	HFONT	hFontOld = (HFONT)::SelectObject( hdc, m_hFontHan );

	// -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- //
	//                           原点                              //
	// -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- //
	// 操作ウィンドウの下に物理座標原点を移動
	POINT poViewPortOld;
	::SetViewportOrgEx(
		hdc,
		((-1 * m_nPreviewHScrollPos) * m_nbmpCompatScale) / COMPAT_BMP_BASE, 
		((m_nPreviewBarHeight + m_nPreviewVScrollPos) * m_nbmpCompatScale) / COMPAT_BMP_BASE,
		&poViewPortOld
	);

	// 以下 0.1mm座標でレンダリング

	// -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- //
	//                           背景                              //
	// -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- //
	// 用紙の描画
	int	nDirectY = -1;	//	Y座標の下をプラス方向にするため？
	::Rectangle( hdc,
		m_nPreview_ViewMarginLeft,
		nDirectY * ( m_nPreview_ViewMarginTop ),
		m_nPreview_ViewMarginLeft + m_nPreview_PaperAllWidth + 1,
		nDirectY * (m_nPreview_ViewMarginTop + m_nPreview_PaperAllHeight + 1 )
	);

	// マージン枠の表示
	CGraphics gr(hdc);
	gr.SetPen( RGB(128,128,128) ); // 2006.08.14 Moca 127を128に変更
	::Rectangle( hdc,
		m_nPreview_ViewMarginLeft + m_pPrintSetting->m_nPrintMarginLX,
		nDirectY * ( m_nPreview_ViewMarginTop + m_pPrintSetting->m_nPrintMarginTY ),
		m_nPreview_ViewMarginLeft + m_nPreview_PaperAllWidth - m_pPrintSetting->m_nPrintMarginRX + 1,
		nDirectY * ( m_nPreview_ViewMarginTop + m_nPreview_PaperAllHeight - m_pPrintSetting->m_nPrintMarginBY )
	);
	gr.ClearPen();

	::SetTextColor( hdc, RGB( 0, 0, 0 ) );

	RECT cRect;	/* 紙の大きさをあらわすRECT */
	cRect.left   = m_nPreview_ViewMarginLeft +                             m_pPrintSetting->m_nPrintMarginLX + 5;
	cRect.right  = m_nPreview_ViewMarginLeft + m_nPreview_PaperAllWidth - (m_pPrintSetting->m_nPrintMarginRX + 5);
	cRect.top    = nDirectY * ( m_nPreview_ViewMarginTop +                              m_pPrintSetting->m_nPrintMarginTY + 5);
	cRect.bottom = nDirectY * ( m_nPreview_ViewMarginTop + m_nPreview_PaperAllHeight - (m_pPrintSetting->m_nPrintMarginBY + 5));

	// -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- //
	//                         テキスト                            //
	// -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- //

	int nHeaderHeight = CPrint::CalcHeaderHeight( m_pPrintSetting );

	// ヘッダー
	if( nHeaderHeight ){
		DrawHeaderFooter( hdc, cRect, true );
	}

	CColorStrategy* pStrategyStart = DrawPageTextFirst( m_nCurPageNum );

	// 印刷/印刷プレビュー ページテキストの描画
	DrawPageText(
		hdc,
		m_nPreview_ViewMarginLeft + m_pPrintSetting->m_nPrintMarginLX,
		m_nPreview_ViewMarginTop  + m_pPrintSetting->m_nPrintMarginTY + nHeaderHeight*2,
		m_nCurPageNum,
		nullptr,
		pStrategyStart
	);

	// フッター
	if( CPrint::CalcFooterHeight( m_pPrintSetting ) ){
		DrawHeaderFooter( hdc, cRect, false );
	}

	// -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- //
	//                          後始末                             //
	// -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- //
	//	印刷前のフォントに戻す
	::SelectObject( hdc, hFontOld );

	// マッピングモードの変更
	::SetMapMode( hdc, nMapModeOld );

	//	印刷用フォント破棄
	DestroyFonts();

	// 物理座標原点をもとに戻す
	::SetViewportOrgEx( hdc, poViewPortOld.x, poViewPortOld.y, nullptr );

	// -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- //
	//                       実画面へ転送                          //
	// -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- //
	// メモリＤＣを利用した再描画の場合はメモリＤＣに描画した内容を画面へコピーする
	RECT rc;
	rc = ps.rcPaint;
	::DPtoLP( hdc, (POINT*)&rc, 2 );
	if( 1 == (m_nbmpCompatScale / COMPAT_BMP_BASE) ){
		::BitBlt(
			hdcOld,
			ps.rcPaint.left,
			ps.rcPaint.top,
			ps.rcPaint.right - ps.rcPaint.left,
			ps.rcPaint.bottom - ps.rcPaint.top,
			hdc,
			ps.rcPaint.left,
			ps.rcPaint.top,
			SRCCOPY
		);
	}
	else{
		int stretchModeOld = SetStretchBltMode( hdcOld, STRETCH_HALFTONE );
		::StretchBlt(
			hdcOld,
			ps.rcPaint.left,
			ps.rcPaint.top,
			ps.rcPaint.right - ps.rcPaint.left,
			ps.rcPaint.bottom - ps.rcPaint.top,
			hdc,
			(ps.rcPaint.left * m_nbmpCompatScale) / COMPAT_BMP_BASE,
			(ps.rcPaint.top * m_nbmpCompatScale) / COMPAT_BMP_BASE,
			((ps.rcPaint.right - ps.rcPaint.left) * m_nbmpCompatScale) / COMPAT_BMP_BASE,
			((ps.rcPaint.bottom - ps.rcPaint.top) * m_nbmpCompatScale) / COMPAT_BMP_BASE,
			SRCCOPY
		);
		SetStretchBltMode( hdcOld, stretchModeOld );
	}
}

/*!
 * @brief WM_SIZEハンドラ
 *
 * @param[in] hWnd 宛先ウインドウのハンドル
 * @param[in] status ステータスコード
 * @param[in] cx クライアント領域の変更後幅
 * @param[in] cy クライアント領域の変更後高さ
 */
void CPrintPreview::OnSize(
	HWND hWnd,
	UINT state,
	int cx,
	int cy
)
{
	if (SIZE_MINIMIZED == state ||
		SIZE_RESTORED == state &&
		!::IsIconic(hWnd))
	{
		// 最小化されたときは何もしない
		return;
	}

	// 編集ウィンドウに処理させる
	FORWARD_WM_SIZE(hWnd, state, cx, cy, Base::DispatchEvent);

	// SIZEBOX問題
	UINT uSizeBoxFlags = SWP_SHOWWINDOW | SWP_DRAWFRAME;
	// 最大化された、または、元に戻した結果最大化表示になった
	if (SIZE_MAXIMIZED == state ||
		SIZE_RESTORED == state &&
		::IsZoomed(hWnd))
	{
		// 最大化されたときはサイズボックスを非表示にする
		uSizeBoxFlags = SWP_HIDEWINDOW;
	}

	const auto cxVScroll = GetSystemMetrics(SM_CXVSCROLL);
	const auto cyHScroll = GetSystemMetrics(SM_CYHSCROLL);

	struct WindowPos {
		HWND hWnd;
		int x;
		int y;
		int cx;
		int cy;
		UINT uFlags;
	};

	const std::array defs{
		WindowPos{ m_hwndPrintPreviewBar, 0, 0, cx, m_nPreviewBarHeight, SWP_NOMOVE | SWP_DRAWFRAME },
		WindowPos{ m_hwndVScrollBar, cx - cxVScroll, m_nPreviewBarHeight, cxVScroll, cy - m_nPreviewBarHeight, SWP_NOREDRAW },
		WindowPos{ m_hwndHScrollBar, 0, cy - cyHScroll, cx - cxVScroll, cyHScroll, SWP_NOREDRAW },
		WindowPos{ m_hwndSizeBox, cx - cxVScroll, cy - cyHScroll, cxVScroll, cyHScroll, SWP_NOSIZE | uSizeBoxFlags },
	};

	const auto hDWP = ::BeginDeferWindowPos(int(std::ssize(defs)));
	for (const auto& def : defs) {
		::DeferWindowPos(
			hDWP,
			def.hWnd,
			nullptr,
			def.x,
			def.y,
			def.cx,
			def.cy,
			def.uFlags | SWP_NOZORDER | SWP_NOREPOSITION
		);
	}
	::EndDeferWindowPos(hDWP);

	WindowDcHolder hdc{ hWnd };
	hdc = ::GetDC( m_pParentWnd->GetHwnd() );
	const auto nMapModeOld = ::SetMapMode( hdc, MM_LOMETRIC );
	::SetMapMode( hdc, MM_ANISOTROPIC );

	/* 出力倍率の変更 */
	SIZE sz{};
	::GetWindowExtEx( hdc, &sz );

	const auto nCx = ::MulDiv(sz.cx, 100, m_nPreview_Zoom);
	const auto nCy = ::MulDiv(sz.cy, 100, m_nPreview_Zoom);
	::SetWindowExtEx( hdc, nCx, nCy, &sz );

	/* ビューのサイズ */
	POINT po{};
	po.x = m_nPreview_PaperAllWidth + m_nPreview_ViewMarginLeft * 2;
	po.y = m_nPreview_PaperAllHeight + m_nPreview_ViewMarginTop * 2;

	::LPtoDP( hdc, &po, 1 );

	/* 再描画用メモリＢＭＰ */
	if( m_hbmpCompatBMP != nullptr ){
		::SelectObject( m_hdcCompatDC, m_hbmpCompatBMPOld );	/* 再描画用メモリＢＭＰ(OLD) */
		::DeleteObject( m_hbmpCompatBMP );
	}

	// 2007.02.11 Moca プレビューを滑らかにする
	m_nbmpCompatScale = apiwrap::IsDlgButtonChecked(m_hwndPrintPreviewBar, IDC_CHECK_ANTIALIAS)
		? COMPAT_BMP_SCALE
		// Win9x: BASE = SCALE で 1:1
		: COMPAT_BMP_BASE;

	m_hbmpCompatBMP = ::CreateCompatibleBitmap( hdc, (cx * m_nbmpCompatScale + COMPAT_BMP_BASE - 1) / COMPAT_BMP_BASE,
		(cy * m_nbmpCompatScale + COMPAT_BMP_BASE - 1) / COMPAT_BMP_BASE);
	m_hbmpCompatBMPOld = (HBITMAP)::SelectObject( m_hdcCompatDC, m_hbmpCompatBMP );

	::SetMapMode( hdc, nMapModeOld );

	hdc = nullptr;

	/* 印刷プレビュー：ビュー幅(ピクセル) */
	m_nPreview_ViewWidth = abs( po.x );
	
	/* 印刷プレビュー：ビュー高さ(ピクセル) */
	m_nPreview_ViewHeight = abs( po.y );
	
	/* 印刷プレビュー スクロールバー初期化 */
	InitPreviewScrollBar(cx, cy);
	
	m_pParentWnd->SetDragPosOrg(CMyPoint(0,0));
	m_pParentWnd->SetDragMode(true);
	FORWARD_WM_MOUSEMOVE(hWnd, 0, 0, 0UL, DispatchEvent);
	m_pParentWnd->SetDragMode(false);

	::InvalidateRect( hWnd, nullptr, TRUE );
}

/*!
	@date 2006.08.14 Moca SB_TOP, SB_BOTTOMへの対応
*/
LRESULT CPrintPreview::OnVScroll( WPARAM wParam, LPARAM lParam )
{
	int			nPreviewVScrollPos;
	SCROLLINFO	si;
	int			nNowPos;
	int			nMove;
	int			nNewPos;
	int			nScrollCode;
	int			nPos;
	HWND		hwndScrollBar;
	nScrollCode = (int) LOWORD(wParam);
	//nPos = (int) HIWORD(wParam);
	hwndScrollBar = (HWND) lParam;
	si.cbSize = sizeof( si );
	si.fMask = SIF_PAGE | SIF_POS | SIF_RANGE | SIF_TRACKPOS;
	::GetScrollInfo( hwndScrollBar, SB_CTL, &si );
	nPos = si.nTrackPos; // 2013.05.30 32bit対応
	nNowPos = -1 * m_nPreviewVScrollPos;
	nNewPos = 0;
	nMove = 0;
	switch( nScrollCode ){
	case SB_LINEUP:
		nMove = -1 * LINE_RANGE_Y;
		break;
	case SB_LINEDOWN:
		nMove = LINE_RANGE_Y;
		break;
	case SB_PAGEUP:
		nMove = -1 * PAGE_RANGE_Y;
		break;
	case SB_PAGEDOWN:
		nMove = PAGE_RANGE_Y;
		break;
	case SB_THUMBPOSITION:
	case SB_THUMBTRACK:
		nMove = nPos - nNowPos;
		break;
	// 2006.08.14 Moca SB_TOP, SB_BOTTOMへの対応
	case SB_TOP:
		nMove = -1 * nNowPos;
		break;
	case SB_BOTTOM:
		nMove = si.nMax - nNowPos;
		break;
	default:
		return 0;
	}
	nNewPos = nNowPos + nMove;
	if( nNewPos < 0 ){
		nNewPos = 0;
	}else
	if( nNewPos > (int)(si.nMax - si.nPage + 1) ){
		nNewPos = (int)(si.nMax - si.nPage + 1);
	}
	nMove = nNowPos - nNewPos;
	nPreviewVScrollPos = -1 * nNewPos;
	if( nPreviewVScrollPos != m_nPreviewVScrollPos ){
		si.fMask = SIF_POS;
		si.nPos = nNewPos;
		::SetScrollInfo( hwndScrollBar, SB_CTL, &si, TRUE);
		m_nPreviewVScrollPos = nPreviewVScrollPos;
		/* 描画 */
		::ScrollWindowEx( m_pParentWnd->GetHwnd(), 0, nMove, nullptr, nullptr, nullptr , nullptr, SW_ERASE | SW_INVALIDATE );
	}
	return 0;
}

/*!
	@date 2006.08.14 Moca SB_LEFT, SB_RIGHTへの対応
*/
LRESULT CPrintPreview::OnHScroll( WPARAM wParam, LPARAM lParam )
{
	int			nPreviewHScrollPos;
	SCROLLINFO	si;
	int			nNowPos;
	int			nMove;
	int			nNewPos;
	int			nScrollCode;
	int			nPos;
	HWND		hwndScrollBar;
	nScrollCode = (int) LOWORD(wParam);
	//nPos = (int) HIWORD(wParam);
	hwndScrollBar = (HWND) lParam;
	si.cbSize = sizeof( si );
	si.fMask = SIF_PAGE | SIF_POS | SIF_RANGE | SIF_TRACKPOS;
	::GetScrollInfo( hwndScrollBar, SB_CTL, &si );
	nPos = si.nTrackPos; // 2013.05.30 32bit対応
	//nNowPos = GetScrollPosだとロジクールのSetPointで不具合があり、nPos == nNowPosになってしまう
	nNowPos = m_nPreviewHScrollPos;
	nMove = 0;
	switch( nScrollCode ){
	case SB_LINEUP:
		nMove = -1 * LINE_RANGE_Y;
		break;
	case SB_LINEDOWN:
		nMove = LINE_RANGE_Y;
		break;
	case SB_PAGEUP:
		nMove = -1 * PAGE_RANGE_Y;
		break;
	case SB_PAGEDOWN:
		nMove = PAGE_RANGE_Y;
		break;
	case SB_THUMBPOSITION:
	case SB_THUMBTRACK:
		nMove = nPos - nNowPos;
		break;
	// 2006.08.14 Moca SB_LEFT, SB_RIGHTへの対応
	case SB_LEFT:
		nMove = -1 * nNowPos;
		break;
	case SB_RIGHT:
		nMove = si.nMax - nNowPos;
		break;
	default:
		return 0;
	}
	nNewPos = nNowPos + nMove;
	if( nNewPos < 0 ){
		nNewPos = 0;
	}else
	if( nNewPos > (int)(si.nMax - si.nPage + 1) ){
		nNewPos = (int)(si.nMax - si.nPage + 1);
	}
	nMove = nNowPos - nNewPos;
	nPreviewHScrollPos = nNewPos;
	if( nPreviewHScrollPos != m_nPreviewHScrollPos ){
		si.fMask = SIF_POS;
		si.nPos = nNewPos;
		::SetScrollInfo( hwndScrollBar, SB_CTL, &si, TRUE);
		m_nPreviewHScrollPos = nPreviewHScrollPos;
		/* 描画 */
		::ScrollWindowEx( m_pParentWnd->GetHwnd(), nMove, 0, nullptr, nullptr, nullptr , nullptr, SW_ERASE | SW_INVALIDATE );
	}
	return 0;
}

/*!
 * @brief WM_COMMANDハンドラ
 *
 * 印刷プレビュー時編集ウィンドウのコマンド処理
 *
 * @param[in] hWnd 宛先ウィンドウのハンドル
 * @param[in] id 送信元コントロールのID
 * @param[in, opt] hWndCtl 送信元コントロールのハンドル
 * @param[in, opt] notifyCode 通知コード
 *
 * @note このメッセージに戻り値はありません。
 */
void CPrintPreview::OnCommand(HWND hWnd, int id, HWND, UINT notifyCode)
{
	if (BN_CLICKED != notifyCode)
	{
		return;
	}

	switch (id) {
	case IDC_BUTTON_PRINTERSELECT:
	{
		// PRINTDLGを初期化
		PRINTDLG pd{};
		pd.Flags = PD_PRINTSETUP | PD_NONETWORKBUTTON;
		pd.hwndOwner = hWnd;

		if (m_cPrint.PrintDlg( &pd, &m_pPrintSettingOrg->m_mdmDevMode )) {
			// 用紙サイズと用紙方向を反映させる 2003.05.03 かろと
			m_pPrintSettingOrg->m_nPrintPaperSize = m_pPrintSettingOrg->m_mdmDevMode.dmPaperSize;
			m_pPrintSettingOrg->m_nPrintPaperOrientation = m_pPrintSettingOrg->m_mdmDevMode.dmOrientation;
			/* 印刷プレビュー スクロールバー初期化 */
			CAppNodeGroupHandle(0).SendMessageToAllEditors(
				MYWM_CHANGESETTING,
				(WPARAM)0,
				(LPARAM)PM_PRINTSETTING,
				hWnd
			);
		}
		break;
	}

	case IDC_BUTTON_PRINTSETTING:
		ExecEditorCommand(F_PRINT_PAGESETUP);
		break;

	case IDC_BUTTON_ZOOMUP:
		OnPreviewZoom(TRUE);
		break;

	case IDC_BUTTON_ZOOMDOWN:
		OnPreviewZoom(FALSE);
		break;

	case IDC_BUTTON_PREVPAGE:
		OnPreviewGoPage(m_nCurPageNum - 1);
		break;

	case IDC_BUTTON_NEXTPAGE:
		OnPreviewGoPage(m_nCurPageNum + 1);
		break;

	case IDC_BUTTON_DIRECTPAGE:
		OnPreviewGoDirectPage();
		break;

	case IDC_CHECK_ANTIALIAS:
		// チェック時、2倍(COMPAT_BMP_SCALE/COMPAT_BMP_BASE)サイズでレンダリングする
		::InvalidateRect(hWnd, nullptr, TRUE);
		break;

	case IDC_BUTTON_HELP:
		MyWinHelp(hWnd, HELP_CONTEXT, ::FuncID_To_HelpContextID(F_PRINT_PREVIEW));
		break;

	case IDOK:
		/* 印刷実行 */
		OnPrint();
		break;

	case IDCANCEL:
		// 印刷プレビューを閉じる
		ExecEditorCommand(F_PRINT_PREVIEW);
		break;

	default:
		break;
	}
}

void CPrintPreview::OnMouseMove(HWND hWnd, int x, int y, UINT keyFlags)
{
	// 編集ウィンドウに処理させる
	FORWARD_WM_MOUSEMOVE(hWnd, x, y, keyFlags, m_pParentWnd->DispatchEvent);

	/* 手カーソル */
	SetHandCursor();		// Hand Cursorを設定 2013/1/29 Uchi

	if (!m_pParentWnd->GetDragMode()) return;

	int			xPos = x;	// horizontal position of cursor
	int			yPos = y;	// vertical position of cursor
	RECT		rc;
	GetClientRect( m_pParentWnd->GetHwnd(), &rc );
	POINT		po;
	po.x = xPos;
	po.y = yPos;
	if( !PtInRect( &rc, po ) ){	//	プレビュー内かチェック。
		return;
	}

	//	Y軸
	SCROLLINFO	siV;
	siV.cbSize = sizeof( siV );
	siV.fMask = SIF_PAGE | SIF_POS | SIF_RANGE | SIF_TRACKPOS;
	GetScrollInfo( m_hwndVScrollBar, SB_CTL, &siV );
	int			nMoveY;
	if( m_SCROLLBAR_VERT ){
		int		nNowPosY = siV.nTrackPos;
		nMoveY = m_pParentWnd->GetDragPosOrg().y - yPos;

		int		nNewPosY = nNowPosY + nMoveY;
		if( nNewPosY < 0 ){
			nNewPosY = 0;
		}else
		if( nNewPosY > (int)(siV.nMax - siV.nPage + 1) ){
			nNewPosY = (int)(siV.nMax - siV.nPage + 1);
		}
		nMoveY = nNowPosY - nNewPosY;
		siV.fMask = SIF_POS;
		siV.nPos = nNewPosY;
		SetScrollInfo( m_hwndVScrollBar, SB_CTL, &siV, TRUE );
		m_nPreviewVScrollPos = -1 * nNewPosY;
	}else{
		nMoveY = 0;
	}

	//	X軸
	SCROLLINFO	siH;
	siH.cbSize = sizeof( siH );
	siH.fMask = SIF_PAGE | SIF_POS | SIF_RANGE | SIF_TRACKPOS;
	GetScrollInfo( m_hwndHScrollBar, SB_CTL, &siH );
	int			nMoveX;
	if( m_SCROLLBAR_HORZ ){
		int		nNowPosX = siH.nTrackPos;
		nMoveX = m_pParentWnd->GetDragPosOrg().x - xPos;
		
		int		nNewPosX = nNowPosX + nMoveX;
		if( nNewPosX < 0 ){
			nNewPosX = 0;
		}else
		if( nNewPosX > (int)(siH.nMax - siH.nPage + 1) ){
			nNewPosX = (int)(siH.nMax - siH.nPage + 1);
		}
		nMoveX = nNowPosX - nNewPosX;
		siH.fMask = SIF_POS;
		siH.nPos = nNewPosX;
		SetScrollInfo( m_hwndHScrollBar, SB_CTL, &siH, TRUE );
		m_nPreviewHScrollPos = nNewPosX;
	}else{
		nMoveX = 0;
	}

	m_pParentWnd->SetDragPosOrg(CMyPoint(xPos,yPos));

	/* 描画 */
	ScrollWindowEx( m_pParentWnd->GetHwnd(), nMoveX, nMoveY, nullptr, nullptr, nullptr , nullptr, SW_ERASE | SW_INVALIDATE );
}

void CPrintPreview::OnChangeSetting()
{
	if( m_bLockSetting ){
		m_bDemandUpdateSetting = true;
		return;
	}
	m_bDemandUpdateSetting = false;
	*m_pPrintSetting = *m_pPrintSettingOrg;
	OnChangePrintSetting();
}

void CPrintPreview::OnChangePrintSetting( void )
{
	const auto hWnd = GetEditWnd().GetHwnd();

	WindowDcHolder hdc{ hWnd };
	hdc = ::GetDC( m_pParentWnd->GetHwnd() );

	::SetMapMode( hdc, MM_LOMETRIC ); //MM_HIMETRIC それぞれの論理単位は、0.01 mm にマップされます
	::SetMapMode( hdc, MM_ANISOTROPIC );

	::EnumFontFamilies(
		hdc,
		nullptr,
		(FONTENUMPROC)CPrintPreview::MyEnumFontFamProc,
		(LPARAM)this
	);
	SelectCharWidthCache( CWM_FONT_PRINT, CWM_CACHE_LOCAL );
	LOGFONT aLogFontArray[] = {m_lfPreviewHan, m_lfPreviewZen};
	InitCharWidthCacheFromDC( aLogFontArray, CWM_FONT_PRINT, hdc );

	bool bLockOld = m_bLockSetting;
	m_bLockSetting = true;

	// 2009.08.08 印刷で用紙サイズ、横指定が効かない問題対応 syat
	/* DEVMODE構造体が設定されていなかったら既定のプリンターを設定 */
	if( m_pPrintSetting->m_mdmDevMode.m_szPrinterDeviceName[0] == L'\0' ){
		GetDefaultPrinterInfo();
	}

	/* 印刷プレビュー表示情報 */
	m_nPreview_LineNumberColumns = 0;	/* 行番号エリアの幅(文字数) */

	/* 行番号を表示するか */
	if( m_pPrintSetting->m_bPrintLineNumber ){
		/* 行番号表示に必要な桁数を計算 */
		m_nPreview_LineNumberColumns = m_pParentWnd->GetActiveView().GetTextArea().DetectWidthOfLineNumberArea_calculate(m_pLayoutMgr_Print.get());
	}
	/* 現在のページ設定の、用紙サイズと用紙方向を反映させる */
	m_pPrintSetting->m_mdmDevMode.dmPaperSize = m_pPrintSetting->m_nPrintPaperSize;
	m_pPrintSetting->m_mdmDevMode.dmOrientation = m_pPrintSetting->m_nPrintPaperOrientation;
	// 用紙サイズ、用紙方向は変更したのでビットを立てる
	m_pPrintSetting->m_mdmDevMode.dmFields |= ( DM_ORIENTATION | DM_PAPERSIZE );
	// 用紙の長さ、幅は決まっていないので、ビットを下ろす
	m_pPrintSetting->m_mdmDevMode.dmFields &= (~DM_PAPERLENGTH );
	m_pPrintSetting->m_mdmDevMode.dmFields &= (~DM_PAPERWIDTH);

	/* 印刷/プレビューに必要な情報を取得 */
	WCHAR	szErrMsg[1024];
	if( !m_cPrint.GetPrintMetrics(
		&m_pPrintSetting->m_mdmDevMode,	/* プリンター設定 DEVMODE用*/
		&m_nPreview_PaperAllWidth,		/* 用紙幅 */
		&m_nPreview_PaperAllHeight,		/* 用紙高さ */
		&m_nPreview_PaperWidth,			/* 用紙印刷有効幅 */
		&m_nPreview_PaperHeight,		/* 用紙印刷有効高さ */
		&m_nPreview_PaperOffsetLeft,	/* 印刷可能位置左端 */
		&m_nPreview_PaperOffsetTop,		/* 印刷可能位置上端 */
		szErrMsg						/* エラーメッセージ格納場所 */
	) ){
		/* エラーの場合、A4縦(210mm×297mm)で初期化 */
		m_nPreview_PaperAllWidth = 210 * 10;	/* 用紙幅 */
		m_nPreview_PaperAllHeight = 297 * 10;	/* 用紙高さ */
		m_nPreview_PaperWidth = 210 * 10;		/* 用紙印刷有効幅 */
		m_nPreview_PaperHeight = 297 * 10;		/* 用紙印刷有効高さ */
		m_nPreview_PaperOffsetLeft = 0;			/* 印刷可能位置左端 */
		m_nPreview_PaperOffsetTop = 0;			/* 印刷可能位置上端 */
		// DEVMODE構造体もA4縦で初期化 2003.07.03 かろと
		m_pPrintSetting->m_mdmDevMode.dmPaperSize = DMPAPER_A4;
		m_pPrintSetting->m_mdmDevMode.dmOrientation = DMORIENT_PORTRAIT;
		m_pPrintSetting->m_mdmDevMode.dmPaperLength = m_nPreview_PaperHeight;
		m_pPrintSetting->m_mdmDevMode.dmPaperWidth = m_nPreview_PaperWidth;
		m_pPrintSetting->m_mdmDevMode.dmFields |= ( DM_ORIENTATION | DM_PAPERSIZE | DM_PAPERLENGTH | DM_PAPERWIDTH);
	}else{
		if( m_pPrintSetting->m_nPrintPaperSize != m_pPrintSetting->m_mdmDevMode.dmPaperSize ){
			WCHAR	szPaperNameOld[256];
			WCHAR	szPaperNameNew[256];
			/* 用紙の名前を取得 */
			CPrint::GetPaperName( m_pPrintSetting->m_nPrintPaperSize , szPaperNameOld );
			CPrint::GetPaperName( m_pPrintSetting->m_mdmDevMode.dmPaperSize , szPaperNameNew );

			TopWarningMessage(
				m_pParentWnd->GetHwnd(),
				LS(STR_ERR_DLGPRNPRVW3),
				m_pPrintSetting->m_mdmDevMode.m_szPrinterDeviceName,
				szPaperNameOld,
				szPaperNameNew
			);
		}
	}
	/* 現在のページ設定の、用紙サイズと用紙方向を反映させる(エラーでA4縦になった場合も考慮してif文の外へ移動 2003.07.03 かろと) */
	m_pPrintSetting->m_nPrintPaperSize = m_pPrintSetting->m_mdmDevMode.dmPaperSize;
	m_pPrintSetting->m_nPrintPaperOrientation = m_pPrintSetting->m_mdmDevMode.dmOrientation;	// 用紙方向の反映忘れを修正 2003/07/03 かろと

	// プリンター設定はここで変更されるがそれぞれのウィンドウで再設定するので更新メッセージは投げない
	*m_pPrintSettingOrg = *m_pPrintSetting;

	m_nPreview_ViewMarginLeft = 8 * 10;		/* 印刷プレビュー：ビュー左端と用紙の間隔(1/10mm単位) */
	m_nPreview_ViewMarginTop = 8 * 10;		/* 印刷プレビュー：ビュー左端と用紙の間隔(1/10mm単位) */

	/* 行あたりの文字数(行番号込み) */
	m_bPreview_EnableColumns = CKetaXInt( CPrint::CalculatePrintableColumns( m_pPrintSetting, m_nPreview_PaperAllWidth, m_nPreview_LineNumberColumns ) );	/* 印字可能桁数/ページ */
	/* 縦方向の行数 */
	m_bPreview_EnableLines = CPrint::CalculatePrintableLines( m_pPrintSetting, m_nPreview_PaperAllHeight );			/* 印字可能行数/ページ */

	// 印字可能領域がない場合は印刷プレビューを終了する 2013.5.10 aroka
	if( m_bPreview_EnableColumns == 0 || m_bPreview_EnableLines == 0 ){
		CEditWnd* pcEditWnd = m_pParentWnd;
		ExecEditorCommand(F_PRINT_PREVIEW);
		// L"印刷ページ設定エラー:印字可能領域がありません"
		pcEditWnd->SendStatusMessage( LS(STR_ERR_DLGPRNPRVW3_1) );
		return;
	}

	/* 印刷用のレイアウト管理情報の初期化 */
	m_pLayoutMgr_Print->Create( m_pParentWnd->GetDocument(), &m_pParentWnd->GetDocument()->m_cDocLineMgr );

	/* 印刷用のレイアウト情報の変更 */
	// タイプ別設定をコピー
	m_typePrint = m_pParentWnd->GetDocument()->m_cDocType.GetDocumentAttribute();
	STypeConfig& ref = m_typePrint;

	ref.m_nMaxLineKetas = 		m_bPreview_EnableColumns;
	ref.m_bWordWrap =			m_pPrintSetting->m_bPrintWordWrap;	/* 英文ワードラップをする */
	//	Sep. 23, 2002 genta LayoutMgrの値を使う
	ref.m_nTabSpace =			m_pParentWnd->GetDocument()->m_cLayoutMgr.GetTabSpaceKetas();
	ref.m_nTsvMode =			m_pParentWnd->GetDocument()->m_cLayoutMgr.m_tsvInfo.m_nTsvMode;

	//@@@ 2002.09.22 YAZAKI
	ref.m_cLineComment.CopyTo(0, L"", -1);	/* 行コメントデリミタ */
	ref.m_cLineComment.CopyTo(1, L"", -1);	/* 行コメントデリミタ2 */
	ref.m_cLineComment.CopyTo(2, L"", -1);	/* 行コメントデリミタ3 */	//Jun. 01, 2001 JEPRO 追加
	ref.m_cBlockComments[0].SetBlockCommentRule(L"", L"");	/* ブロックコメントデリミタ */
	ref.m_cBlockComments[1].SetBlockCommentRule(L"", L"");	/* ブロックコメントデリミタ2 */

	ref.m_nStringType =			0;		/* 文字列区切り記号エスケープ方法  0=[\"][\'] 1=[""][''] */
	ref.m_ColorInfoArr[COLORIDX_COMMENT].m_bDisp = false;
	ref.m_ColorInfoArr[COLORIDX_SSTRING].m_bDisp = false;
	ref.m_ColorInfoArr[COLORIDX_WSTRING].m_bDisp = false;
	ref.m_bKinsokuHead = m_pPrintSetting->m_bPrintKinsokuHead,	/* 行頭禁則する */	//@@@ 2002.04.08 MIK
	ref.m_bKinsokuTail = m_pPrintSetting->m_bPrintKinsokuTail,	/* 行末禁則する */	//@@@ 2002.04.08 MIK
	ref.m_bKinsokuRet = m_pPrintSetting->m_bPrintKinsokuRet,	/* 改行文字をぶら下げる */	//@@@ 2002.04.13 MIK
	ref.m_bKinsokuKuto = m_pPrintSetting->m_bPrintKinsokuKuto,	/* 句読点をぶら下げる */	//@@@ 2002.04.17 MIK
	m_pLayoutMgr_Print->SetLayoutInfo( true, false, ref, ref.m_nTabSpace, ref.m_nTsvMode, ref.m_nMaxLineKetas,
		CLayoutXInt(m_pPrintSetting->m_nPrintFontWidth),
	nullptr );
	m_nAllPageNum = (WORD)((Int)m_pLayoutMgr_Print->GetLineCount() / ( m_bPreview_EnableLines * m_pPrintSetting->m_nPrintDansuu ));		/* 全ページ数 */
	if( 0 < m_pLayoutMgr_Print->GetLineCount() % ( m_bPreview_EnableLines * m_pPrintSetting->m_nPrintDansuu ) ){
		m_nAllPageNum++;
	}
	if( m_nAllPageNum <= m_nCurPageNum ){	/* 現在のページ */
		m_nCurPageNum = 0;
	}

	/* WM_SIZE 処理 */
	CMyRect rc;
	::GetClientRect(hWnd, &rc);
	FORWARD_WM_SIZE(hWnd, SIZE_RESTORED, rc.Width(), rc.Height(), ::SendMessageW);
	hdc = nullptr;

	/* プレビュー ページ指定 */
	OnPreviewGoPage( m_nCurPageNum );
	m_bLockSetting = bLockOld;

	// 2014.07.23 レイアウト行番号で行番号幅が合わない時は再計算
	if( m_pPrintSetting->m_bPrintLineNumber ){
		/* 行番号表示に必要な桁数を計算 */
		int tempLineNum = m_pParentWnd->GetActiveView().GetTextArea().DetectWidthOfLineNumberArea_calculate(m_pLayoutMgr_Print.get());
		if( m_nPreview_LineNumberColumns != tempLineNum ){
			OnChangeSetting();
		}
	}
	if( m_bDemandUpdateSetting ){
		// やりなおし
		OnChangeSetting();
	}
	return;
}

/*! @brief ページ番号直接指定によるジャンプ

	@author Moca
**/
void CPrintPreview::OnPreviewGoDirectPage( void )
{
	constexpr auto INPUT_PAGE_NUM_LEN = 12;

	std::wstring pageNum;
	pageNum = std::to_wstring(m_nCurPageNum + 1);
	pageNum.resize(INPUT_PAGE_NUM_LEN, L'\0');

	if (auto& cDlgInput1 = *CDlgInput1::getInstance();
		cDlgInput1.DoModal(
			m_hwndPrintPreviewBar,
			// L"プレビューページ指定"
			LS(STR_ERR_DLGPRNPRVW5),
			// L"表示するページ番号を指定してください。(1 - %d)"
			strprintf(LS(STR_ERR_DLGPRNPRVW4), m_nAllPageNum + 1),
			pageNum,
			[] (HWND, std::wstring_view text, size_t) {
				if (text.empty()) return -1;
				if (std::ranges::all_of(text, WCODE::Is09)) return -1;
				return 1;
			}
		)
	)
	{
		const auto nPage = std::stoi(pageNum);
		OnPreviewGoPage( nPage - 1 );
	}
}

void CPrintPreview::OnPreviewGoPage( int nPage )
{
	if( m_nAllPageNum <= nPage ){	/* 現在のページ */
		nPage = m_nAllPageNum - 1;
	}
	if( 0 > nPage ){				/* 現在のページ */
		nPage = 0;
	}
	m_nCurPageNum = (short)nPage;

	//	2008.01.29 nasukoji	印刷枚数が2枚の時操作できなくなることへの対処（SetFocusを移動）
	//	2008.02.01 genta : ボタンのフォーカスが元の動作になるようにするため，
	//		前ボタンのDisableを後ろへ移動した．
	//		操作できない現象は「次へ」がDisableにも関わらずフォーカスを与えていたため．
	//		次・前どちらも，ボタン有効化→フォーカス移動→ボタン無効化の順にした
	if( 0 < m_nCurPageNum ){
		//	前のページボタンをオン
		::EnableWindow( ::GetDlgItem( m_hwndPrintPreviewBar, IDC_BUTTON_PREVPAGE ), TRUE );
	}

	if( m_nAllPageNum <= m_nCurPageNum + 1 ){
		//	最後のページのときは、次のページボタンをオフ。
		//	Jul. 18, 2001 genta FocusのあるWindowをDisableにすると操作できなくなるのを回避
		//	Mar. 9, 2003 genta 1ページしか無いときは「前へ」ボタンもDisableされているので、
		//	最後のページまで達したら「戻る」にフォーカスを移すように
		::SetFocus( ::GetDlgItem( m_hwndPrintPreviewBar, IDCANCEL ));
		::EnableWindow( ::GetDlgItem( m_hwndPrintPreviewBar, IDC_BUTTON_NEXTPAGE ), FALSE );
	}else{
		//	次のページボタンをオン。
		::EnableWindow( ::GetDlgItem( m_hwndPrintPreviewBar, IDC_BUTTON_NEXTPAGE ), TRUE );
	}

	if( 0 == m_nCurPageNum ){
		//	最初のページのときは、前のページボタンをオフ。
		//	Jul. 18, 2001 genta FocusのあるWindowをDisableにすると操作できなくなるのを回避
		::SetFocus( ::GetDlgItem( m_hwndPrintPreviewBar, IDC_BUTTON_NEXTPAGE ));
		::EnableWindow( ::GetDlgItem( m_hwndPrintPreviewBar, IDC_BUTTON_PREVPAGE ), FALSE );
	}

	std::wstring szEdit{};
	szEdit = strprintf(LS(STR_ERR_DLGPRNPRVW6), m_nCurPageNum + 1, m_nAllPageNum);
	apiwrap::SetDlgItemTextW(m_hwndPrintPreviewBar, IDC_STATIC_PAGENUM, szEdit);

	szEdit = strprintf(L"%d %%", m_nPreview_Zoom);
	apiwrap::SetDlgItemTextW(m_hwndPrintPreviewBar, IDC_STATIC_ZOOM, szEdit);

	::InvalidateRect( m_pParentWnd->GetHwnd(), nullptr, TRUE );
	return;
}

void CPrintPreview::OnPreviewZoom( BOOL bZoomUp )
{
	if( bZoomUp ){
		m_nPreview_Zoom += 10;	/* 印刷プレビュー倍率 */
		if( MAX_PREVIEW_ZOOM < m_nPreview_Zoom ){
			m_nPreview_Zoom = MAX_PREVIEW_ZOOM;
		}
	}else{
		/* スクロール位置を調整 */
		m_nPreviewVScrollPos = 0;
		m_nPreviewHScrollPos = 0;

		m_nPreview_Zoom -= 10;	/* 印刷プレビュー倍率 */
		if( MIN_PREVIEW_ZOOM > m_nPreview_Zoom ){
			m_nPreview_Zoom = MIN_PREVIEW_ZOOM;
		}
	}
	
	//	縮小ボタンのON/OFF
	auto bEnableZoomDown = MIN_PREVIEW_ZOOM < m_nPreview_Zoom;
	if (MIN_PREVIEW_ZOOM == m_nPreview_Zoom) {
		// 2013.05.30 FocusがDisableなウィンドウだとマウススクロールできない対策
		HWND focus = ::GetFocus();
		if( focus == GetDlgItem( m_hwndPrintPreviewBar, IDC_BUTTON_ZOOMDOWN ) ){
			::SetFocus( m_pParentWnd->GetHwnd() );
		}
	}
	apiwrap::EnableDlgItem(m_hwndPrintPreviewBar, IDC_BUTTON_ZOOMDOWN, bEnableZoomDown);

	//	拡大ボタンのON/OFF
	auto bEnableZoomUp = m_nPreview_Zoom < MAX_PREVIEW_ZOOM;
	if (MAX_PREVIEW_ZOOM == m_nPreview_Zoom) {
		// 2013.05.30 FocusがDisableなウィンドウだとマウススクロールできない対策
		HWND focus = ::GetFocus();
		if( focus == GetDlgItem( m_hwndPrintPreviewBar, IDC_BUTTON_ZOOMUP ) ){
			::SetFocus( m_pParentWnd->GetHwnd() );
		}
	}
	apiwrap::EnableDlgItem(m_hwndPrintPreviewBar, IDC_BUTTON_ZOOMUP, bEnableZoomUp);

	std::wstring szEdit{};
	szEdit = strprintf(L"%d %%", m_nPreview_Zoom);
	apiwrap::SetDlgItemTextW(m_hwndPrintPreviewBar, IDC_STATIC_ZOOM, szEdit);

	::InvalidateRect( m_pParentWnd->GetHwnd(), nullptr, TRUE );

	return;
}

/*!
	印刷
*/
void CPrintPreview::OnPrint( void )
{
	HDC			hdc;
	WCHAR		szJobName[256 + 1];
	WCHAR		szProgress[100];
	WCHAR		szErrMsg[1024];
	int			nDirectY = -1;
	int			i;
	HFONT		hFontOld;	//	OnPrint以前のフォント

	if( 0 == m_nAllPageNum ){
		TopWarningMessage( m_pParentWnd->GetHwnd(), LS(STR_ERR_DLGPRNPRVW7) );
		return;
	}

	/* プリンターに渡すジョブ名を生成 */
	if( ! m_pParentWnd->GetDocument()->m_cDocFile.GetFilePathClass().IsValidPath() ){	/* 現在編集中のファイルのパス */
		wcscpy( szJobName, LS(STR_NO_TITLE2) );
	}else{
		WCHAR	szFileName[_MAX_FNAME];
		WCHAR	szExt[_MAX_EXT];
		_wsplitpath_s( m_pParentWnd->GetDocument()->m_cDocFile.GetFilePath(), nullptr, 0, nullptr, 0, szFileName, std::size(szFileName), szExt, std::size(szExt) );
		auto_snprintf_s(szJobName, std::size(szJobName), L"%s%s", szFileName, szExt );
	}

	/* 印刷範囲を指定できるプリンターダイアログを作成 */
	//	2003.05.02 かろと
	PRINTDLG pd;
	memset_raw( &pd, 0, sizeof(pd) );
#ifndef _DEBUG
// Debugモードで、hwndOwnerを指定すると、Win2000では落ちるので・・・
	pd.hwndOwner = m_pParentWnd->GetHwnd();
#endif
	pd.nMinPage = 1;
	pd.nMaxPage = m_nAllPageNum;
	pd.nFromPage = 1;
	pd.nToPage = m_nAllPageNum;
	pd.Flags = PD_ALLPAGES | PD_NOSELECTION | PD_USEDEVMODECOPIESANDCOLLATE;

	m_bLockSetting = true; // プリント設定でページ数がきまるのでロックする

	if( !m_cPrint.PrintDlg(&pd, &m_pPrintSetting->m_mdmDevMode) ){
		m_bLockSetting = false;
		if( m_bDemandUpdateSetting ){
			OnChangePrintSetting();
		}
		return;
	}
	if( m_pPrintSettingOrg->m_mdmDevMode != m_pPrintSetting->m_mdmDevMode ){
		m_pPrintSettingOrg->m_mdmDevMode = m_pPrintSetting->m_mdmDevMode;
		// 自分はLockで更新しない
		CAppNodeGroupHandle(0).PostMessageToAllEditors(
			MYWM_CHANGESETTING,
			(WPARAM)0,
			(LPARAM)PM_PRINTSETTING,
			CEditWnd::getInstance()->GetHwnd()
		);
	}

	// 印刷開始ページと、印刷ページ数を確認
	WORD		nFrom;
	WORD		nNum;
	if( 0 != (pd.Flags & PD_PAGENUMS) ){	// 2003.05.02 かろと
		nFrom = pd.nFromPage - 1;
		nNum  = pd.nToPage - nFrom;
	}else{
		nFrom = 0;
		nNum  = m_nAllPageNum;
	}

	/* 印刷過程を表示して、キャンセルするためのダイアログを作成 */
	CDlgCancel	cDlgPrinting;
	cDlgPrinting.DoModeless( m_pParentWnd->GetAppInstance(), m_pParentWnd->GetHwnd(), IDD_PRINTING );
	ApiWrap::DlgItem_SetText( cDlgPrinting.GetHwnd(), IDC_STATIC_JOBNAME, szJobName );
	ApiWrap::DlgItem_SetText( cDlgPrinting.GetHwnd(), IDC_STATIC_PROGRESS, L"" );	// XPS対応 2013/5/8 Uchi

	/* 親ウィンドウを無効化 */
	::EnableWindow( m_pParentWnd->GetHwnd(), FALSE );

	// 2013.06.10 Moca キーワード強調設定をロックして、印刷中に共通設定を更新されないようにする
	CShareDataLockCounter lock;

	/* 印刷 ジョブ開始 */
	if( !m_cPrint.PrintOpen(
		szJobName,
		&m_pPrintSetting->m_mdmDevMode,	/* プリンター設定 DEVMODE用*/
		&hdc,
		szErrMsg						/* エラーメッセージ格納場所 */
	) ){
//		MYTRACE( L"%s\n", szErrMsg );
	}

	// 印刷用半角フォントと、印刷用全角フォントを作成
	CreateFonts( hdc );
	// 現在のフォントを印刷用半角フォントに設定＆以前のフォントを保持
	hFontOld = (HFONT)::SelectObject( hdc, m_hFontHan );

	/* 紙の大きさをあらわすRECTを設定 */
	RECT cRect;
	cRect.left   =                             m_pPrintSetting->m_nPrintMarginLX - m_nPreview_PaperOffsetLeft + 5;
	cRect.right  = m_nPreview_PaperAllWidth - (m_pPrintSetting->m_nPrintMarginRX + m_nPreview_PaperOffsetLeft + 5);
	cRect.top    = nDirectY * (                              m_pPrintSetting->m_nPrintMarginTY - m_nPreview_PaperOffsetTop + 5 );
	cRect.bottom = nDirectY * ( m_nPreview_PaperAllHeight - (m_pPrintSetting->m_nPrintMarginBY + m_nPreview_PaperOffsetTop + 5) );

	/* ヘッダー・フッターの$pを展開するために、m_nCurPageNumを保持 */
	WORD	nCurPageNumOld = m_nCurPageNum;
	CColorStrategy* pStrategy = DrawPageTextFirst( m_nCurPageNum );
	for( i = 0; i < nNum; ++i ){
		m_nCurPageNum = nFrom + (WORD)i;

		/* 印刷過程を表示 */
		//	Jun. 18, 2001 genta ページ番号表示の計算ミス修正
		auto_sprintf_s( szProgress, L"%d/%d", i + 1, nNum );
		ApiWrap::DlgItem_SetText( cDlgPrinting.GetHwnd(), IDC_STATIC_PROGRESS, szProgress );

		/* 印刷 ページ開始 */
		m_cPrint.PrintStartPage( hdc );

		//	From Here Jun. 26, 2003 かろと / おきた
		//	Windows 95/98ではStartPage()関数の呼び出し時に、属性はリセットされて既定値へ戻ります．
		//	このとき開発者は次のページの印刷を始める前にオブジェクトを選択し直し，
		//	マッピングモードをもう一度設定しなければなりません
		//	Windows NT/2000ではStartPageでも属性はリセットされません．

		/* マッピングモードの変更 */
		::SetMapMode( hdc, MM_LOMETRIC );		//それぞれの論理単位は、0.1 mm にマップされます
		::SetMapMode( hdc, MM_ANISOTROPIC );	//論理単位は、任意にスケーリングされた軸上の任意の単位にマップされます

		// 現在のフォントを印刷用半角フォントに設定
		::SelectObject( hdc, m_hFontHan );
		//	To Here Jun. 26, 2003 かろと / おきた

		int nHeaderHeight = CPrint::CalcHeaderHeight( m_pPrintSetting );

		// ヘッダー印刷
		if( nHeaderHeight ){
			DrawHeaderFooter( hdc, cRect, true );
		}

		const CLayoutInt	nPageTopLineNum = CLayoutInt( ((nFrom + i) * m_pPrintSetting->m_nPrintDansuu) * m_bPreview_EnableLines );
		const CLayout*		pcPageTopLayout = m_pLayoutMgr_Print->SearchLineByLayoutY( nPageTopLineNum );
		if (m_pPrintSetting->m_bColorPrint
			&& !(i == 0)
			&& pcPageTopLayout->GetLogicOffset() == 0) {
			pStrategy = m_pool->GetStrategyByColor(pcPageTopLayout->GetColorTypePrev());
			m_pool->NotifyOnStartScanLogic();
			if (pStrategy) {
				pStrategy->InitStrategyStatus();
				pStrategy->SetStrategyColorInfo(pcPageTopLayout->GetColorInfo());
			}
		}
		// 印刷/印刷プレビュー ページテキストの描画
		pStrategy = DrawPageText(
			hdc,
			m_pPrintSetting->m_nPrintMarginLX - m_nPreview_PaperOffsetLeft ,
			m_pPrintSetting->m_nPrintMarginTY - m_nPreview_PaperOffsetTop + nHeaderHeight*2,
			nFrom + i,
			&cDlgPrinting,
			pStrategy
		);

		// フッター印刷
		if( CPrint::CalcFooterHeight( m_pPrintSetting ) ){
			DrawHeaderFooter( hdc, cRect, false );
		}

		/* 印刷 ページ終了 */
		m_cPrint.PrintEndPage( hdc );

		/* 中断ボタン押下チェック */
		if( cDlgPrinting.IsCanceled() ){
			break;
		}
	}
	//	印刷前のフォントに戻す 2003.05.02 かろと hdc解放の前に処理順序を変更
	::SelectObject( hdc, hFontOld );

	/* 印刷 ジョブ終了 */
	m_cPrint.PrintClose( hdc );

	//	印刷用フォント破棄
	DestroyFonts();

	::EnableWindow( m_pParentWnd->GetHwnd(), TRUE );
	cDlgPrinting.CloseDialog( 0 );

	m_nCurPageNum = nCurPageNumOld;

	m_bLockSetting = false;

	// 印刷が終わったら、Previewから抜ける 2003.05.02 かろと
	ExecEditorCommand(F_PRINT_PREVIEW);

	return;
}

// Tab文字をSpace文字に置換え
static void Tab2Space(wchar_t* pTrg)
{
	for (;*pTrg != L'\0'; pTrg++) {
		if (*pTrg == L'\t')	*pTrg = L' ';
	}
}

/*! 印刷/印刷プレビュー ヘッダー･フッターの描画
*/
void CPrintPreview::DrawHeaderFooter( HDC hdc, const CMyRect& rect, bool bHeader )
{
	bool		bFontSetting = (bHeader ? m_pPrintSetting->m_lfHeader.lfFaceName[0] : m_pPrintSetting->m_lfFooter.lfFaceName[0]) != L'\0';
	const int	nWorkLen = 1024;
	wchar_t		szWork[1024 + 1];
	int			nLen;

	if (bFontSetting) {
		// フォント指定有り
		HFONT	hFontForce = nullptr;
		HFONT	hFontOld = nullptr;

		// フォント作成
		LOGFONT	lf = (bHeader ? m_pPrintSetting->m_lfHeader : m_pPrintSetting->m_lfFooter);
		lf.lfHeight = -( bHeader ? m_pPrintSetting->m_nHeaderPointSize : m_pPrintSetting->m_nFooterPointSize) * 254 / 720;	// フォントのサイズ計算(pt->1/10mm)
		hFontForce = ::CreateFontIndirect( &lf );

		// フォント設定
		hFontOld = (HFONT)::SelectObject( hdc, hFontForce );

		// TextMetricの取得
		TEXTMETRIC	tm;
		::GetTextMetrics( hdc, &tm );

		// Y座標基準
		int		nY = bHeader ? rect.top : rect.bottom + tm.tmHeight;

		// 左寄せ
		CSakuraEnvironment::ExpandParameter(
			bHeader ? m_pPrintSetting->m_szHeaderForm[POS_LEFT] : m_pPrintSetting->m_szFooterForm[POS_LEFT],
			szWork, nWorkLen);
		Tab2Space( szWork );
		::ExtTextOut(
			hdc,
			rect.left,
			nY,
			0,
			nullptr,
			PSZ_ARGS(szWork),
			nullptr
		);

		// 中央寄せ
		CSakuraEnvironment::ExpandParameter(
			bHeader ? m_pPrintSetting->m_szHeaderForm[POS_CENTER] : m_pPrintSetting->m_szFooterForm[POS_CENTER],
			szWork, nWorkLen);
		Tab2Space( szWork );
		SIZE	Size;
		nLen = (int)wcslen(szWork);
		::GetTextExtentPoint32W( hdc, szWork, nLen, &Size);		//テキスト幅
		::ExtTextOut(
			hdc,
			( rect.right + rect.left - Size.cx) / 2,
			nY,
			0,
			nullptr,
			szWork,
			nLen,
			nullptr
		);

		// 右寄せ
		CSakuraEnvironment::ExpandParameter(
			bHeader ? m_pPrintSetting->m_szHeaderForm[POS_RIGHT] : m_pPrintSetting->m_szFooterForm[POS_RIGHT],
			szWork, nWorkLen);
		Tab2Space( szWork );
		nLen = (int)wcslen(szWork);
		::GetTextExtentPoint32W( hdc, szWork, nLen, &Size);		//テキスト幅
		::ExtTextOut(
			hdc,
			rect.right - Size.cx,
			nY,
			0,
			nullptr,
			szWork,
			nLen,
			nullptr
		);
		// フォントの戻し
		::SelectObject( hdc, hFontOld );
		::DeleteObject( hFontForce );
	}
	else {
		int		nTextWidth;

		// 文字間隔
		int nDx = m_pPrintSetting->m_nPrintFontWidth;
		int spaceing = 0;

		// Y座標基準
		int nY = bHeader ? rect.top : rect.bottom + m_pPrintSetting->m_nPrintFontHeight;

		// 左寄せ
		CSakuraEnvironment::ExpandParameter(
			bHeader ? m_pPrintSetting->m_szHeaderForm[POS_LEFT] : m_pPrintSetting->m_szFooterForm[POS_LEFT],
			szWork, nWorkLen);
		nLen = (int)wcslen( szWork );
		Print_DrawLine(
			hdc,
			CMyPoint(
				rect.left,
				nY
			),
			szWork,
			nLen,
			0,
			nLen,
			CLayoutInt(0)
		);

		// 中央寄せ
		CSakuraEnvironment::ExpandParameter(
			bHeader ? m_pPrintSetting->m_szHeaderForm[POS_CENTER] : m_pPrintSetting->m_szFooterForm[POS_CENTER],
			szWork, nWorkLen);
		nLen = (int)wcslen( szWork );
		std::vector<int> vDxArray;
		nTextWidth = CTextMetrics::CalcTextWidth2(szWork, nLen, nDx, spaceing, vDxArray); //テキスト幅
		Print_DrawLine(
			hdc,
			CMyPoint(
				( rect.right + rect.left - nTextWidth) / 2,
				nY
			),
			szWork,
			nLen,
			0,
			nLen,
			CLayoutInt(0)
		);

		// 右寄せ
		CSakuraEnvironment::ExpandParameter(
			bHeader ? m_pPrintSetting->m_szHeaderForm[POS_RIGHT] : m_pPrintSetting->m_szFooterForm[POS_RIGHT],
			szWork, nWorkLen);
		nLen = (int)wcslen( szWork );
		nTextWidth = CTextMetrics::CalcTextWidth2(szWork, nLen, nDx, spaceing, vDxArray); //テキスト幅
		Print_DrawLine(
			hdc,
			CMyPoint(
				rect.right - nTextWidth,
				nY
			),
			szWork,
			nLen,
			0,
			nLen,
			CLayoutInt(0)
		);
	}
}

/* 印刷/印刷プレビュー ページテキストの色分け処理
	最初のページ用
	@date 2013.05.19 Moca 新規追加 
*/
CColorStrategy* CPrintPreview::DrawPageTextFirst(int nPageNum)
{
	// ページトップの色指定を取得
	CColorStrategy*	pStrategy = nullptr;
	if (m_pPrintSetting->m_bColorPrint) {
		m_pool = CColorStrategyPool::getInstance();
		m_pool->SetCurrentView(&(m_pParentWnd->GetActiveView()));

		const CLayoutInt	nPageTopLineNum = CLayoutInt( (nPageNum * m_pPrintSetting->m_nPrintDansuu) * m_bPreview_EnableLines );
		const CLayout*		pcPageTopLayout = m_pLayoutMgr_Print->SearchLineByLayoutY( nPageTopLineNum );

		if (pcPageTopLayout != nullptr) {
			const CLogicInt		nPageTopOff = pcPageTopLayout->GetLogicOffset();

			// ページトップの物理行の先頭を検索
			while (pcPageTopLayout->GetLogicOffset()) {
				pcPageTopLayout = pcPageTopLayout->GetPrevLayout();
			}

			// 論理行先頭のCColorStrategy取得
			pStrategy = m_pool->GetStrategyByColor( pcPageTopLayout->GetColorTypePrev() );
			m_pool->NotifyOnStartScanLogic();
			if (pStrategy) {
				pStrategy->InitStrategyStatus();
				pStrategy->SetStrategyColorInfo(pcPageTopLayout->GetColorInfo());
			}
			if (nPageTopOff) {
				CStringRef	csr = pcPageTopLayout->GetDocLineRef()->GetStringRefWithEOL();
				CLogicInt	iLogic;
				for ( iLogic = 0; iLogic < nPageTopOff; ++iLogic) {
					bool bChange;
					pStrategy = GetColorStrategy( csr, iLogic, pStrategy, bChange );
				}
			}
		}
	}
	return pStrategy;
}

/* 印刷/印刷プレビュー ページテキストの描画
	DrawPageTextでは、行番号を（半角フォントで）印刷。
	本文はPrint_DrawLineにお任せ
	@date 2006.08.14 Moca 共通式のくくりだしと、コードの整理 
	@date 2013.05.19 Moca 色分け処理のpStrategyをページをまたいで利用する
*/
CColorStrategy* CPrintPreview::DrawPageText(
	HDC				hdc,
	int				nOffX,
	int				nOffY,
	int				nPageNum,
	CDlgCancel*		pCDlgCancel,
	CColorStrategy* pStrategyStart
)
{
	int				nDirectY = -1;

	const int		nLineHeight = m_pPrintSetting->m_nPrintFontHeight + ( m_pPrintSetting->m_nPrintFontHeight * m_pPrintSetting->m_nPrintLineSpacing / 100 );
	// 段と段の間隔の幅
	const int		nDanWidth = (Int)m_bPreview_EnableColumns * m_pPrintSetting->m_nPrintFontWidth + m_pPrintSetting->m_nPrintDanSpace;
	// 行番号の幅
	const int		nLineNumWidth = m_nPreview_LineNumberColumns * m_pPrintSetting->m_nPrintFontWidth;

	/* 半角フォントの情報を取得＆半角フォントに設定 */

	// ページトップの色指定を取得
	CColorStrategy*	pStrategy = pStrategyStart;

	int				nDan;	//	段数カウンタ
	int				i;		//	行数カウンタ
	for( nDan = 0; nDan < m_pPrintSetting->m_nPrintDansuu; ++nDan ){
		// 本文1桁目の左隅の座標(行番号がある場合はこの座標より左側)
		const int nBasePosX = nOffX + nDanWidth * nDan + nLineNumWidth * (nDan + 1);
		
		const int charWidth = m_pPrintSetting->m_nPrintFontWidth;
		for( i = 0; i < m_bPreview_EnableLines; ++i ){
			if( nullptr != pCDlgCancel ){
				/* 処理中のユーザー操作を可能にする */
				if( !::BlockingHook( pCDlgCancel->GetHwnd() ) ){
					return nullptr;
				}
			}

			/*	現在描画しようとしている行の物理行数（折り返しごとにカウントした行数）
				関係するものは、
				「ページ数（nPageNum）」
				「段数（m_pPrintSetting->m_nPrintDansuu）」
				「段数が1のときに、1ページあたりに何行入るか（m_bPreview_EnableLines）」
			*/
			const CLayoutInt nLineNum = CLayoutInt( (nPageNum * m_pPrintSetting->m_nPrintDansuu + nDan) * m_bPreview_EnableLines + i );
			const CLayout*	pcLayout = m_pLayoutMgr_Print->SearchLineByLayoutY( nLineNum );
			if( nullptr == pcLayout ){
				break;
			}
			/* 行番号を表示するか */
			if( m_pPrintSetting->m_bPrintLineNumber ){
				StaticString<64> szLineNum{};	//	行番号を入れる。
				/* 行番号の表示 false=折り返し単位／true=改行単位 */
				if( m_pParentWnd->GetDocument()->m_cDocType.GetDocumentAttribute().m_bLineNumIsCRLF ){
					/* 論理行番号表示モード */
					if( 0 != pcLayout->GetLogicOffset() ){ //折り返しレイアウト行
						wcscpy_s( szLineNum, L" " );
					}else{
						szLineNum = std::to_wstring(pcLayout->GetLogicLineNo() + 1);	/* 対応する論理行番号 */
					}
				}
				else{
					/* 物理行(レイアウト行)番号表示モード */
					szLineNum = std::to_wstring( size_t(nLineNum) + 1);
				}

				/* 行番号区切り  0=なし 1=縦線 2=任意 */
				if( 2 == m_pParentWnd->GetDocument()->m_cDocType.GetDocumentAttribute().m_nLineTermType ){
					wchar_t szLineTerm[2];
					szLineTerm[0] = m_pParentWnd->GetDocument()->m_cDocType.GetDocumentAttribute().m_cLineTermChar;	/* 行番号区切り文字 */
					szLineTerm[1] = L'\0';
					wcscat_s( szLineNum, szLineTerm );
				}
				else{
					wcscat_s( szLineNum, L" " );
				}

				//文字列長
				const auto nLineCols = szLineNum.Length();

				//文字間隔配列を生成
				std::vector<int> vDxArray;
				int spacing = 0;
				const int* pDxArray = CTextMetrics::GenerateDxArray(&vDxArray, szLineNum, nLineCols, m_pPrintSetting->m_nPrintFontWidth, spacing);

				::ExtTextOut(
					hdc,
					nBasePosX - nLineCols * charWidth,
					nDirectY * ( nOffY + nLineHeight * i + ( m_pPrintSetting->m_nPrintFontHeight - m_nAscentHan ) ),
					0,
					nullptr,
					szLineNum,
					nLineCols,
					pDxArray
				);
			}

			const int nLineLen = pcLayout->GetLengthWithoutEOL();
			if( 0 == nLineLen ){
				continue;
			}

			// 物理行頭の色指定を取得
			if (m_pPrintSetting->m_bColorPrint
				&& !(nDan == 0 && i == 0)
				&& pcLayout->GetLogicOffset() == 0) {
				pStrategy = m_pool->GetStrategyByColor(pcLayout->GetColorTypePrev());
				m_pool->NotifyOnStartScanLogic();
				if (pStrategy) {
					pStrategy->InitStrategyStatus();
					pStrategy->SetStrategyColorInfo(pcLayout->GetColorInfo());
				}
			}
			// 印刷／プレビュー 行描画
			pStrategy = Print_DrawLine(
				hdc,
				CMyPoint(
					nBasePosX,
					nDirectY * ( nOffY + nLineHeight * i )
				),
				pcLayout->GetDocLineRef()->GetPtr(),	// pcLayout->GetPtr(),
				(Int)pcLayout->GetDocLineRef()->GetLengthWithEOL(),
				(Int)pcLayout->GetLogicOffset(),
				nLineLen,
				pcLayout->GetIndent(), // 2006.05.16 Add Moca. レイアウトインデント分ずらす。
				m_pPrintSetting->m_bColorPrint ? pcLayout : nullptr,
				pStrategy
			);
		}

		// 2006.08.14 Moca 行番号が縦線の場合は1度に引く
		if( m_pPrintSetting->m_bPrintLineNumber &&
				1 == m_pParentWnd->GetDocument()->m_cDocType.GetDocumentAttribute().m_nLineTermType ){
			// 縦線は本文と行番号の隙間1桁の中心に作画する(画面作画では、右詰め)
			::MoveToEx( hdc,
				nBasePosX - (m_pPrintSetting->m_nPrintFontWidth / 2 ),
				nDirectY * nOffY,
				nullptr );
			::LineTo( hdc,
				nBasePosX - (m_pPrintSetting->m_nPrintFontWidth / 2 ),
				nDirectY * ( nOffY + nLineHeight * i )
			);
		}
	}
	return pStrategy;
}

/* 印刷プレビュー スクロールバー初期化 */
void CPrintPreview::InitPreviewScrollBar(int cx, int cy)
{
	if( nullptr != m_hwndVScrollBar ){
		/* 垂直スクロールバー */
		SCROLLINFO	si{};
		si.cbSize = sizeof( si );
		si.fMask = SIF_ALL | SIF_DISABLENOSCROLL;
		si.nMin  = 0;

		if( m_nPreview_ViewHeight <= cy - m_nPreviewBarHeight ){
			si.nMax  = cy - m_nPreviewBarHeight;			/* 全幅 */
			si.nPage = cy - m_nPreviewBarHeight;			/* 表示域の桁数 */
			si.nPos  = -1 * m_nPreviewVScrollPos;	/* 表示域の一番左の位置 */
			si.nTrackPos = 0;
			m_SCROLLBAR_VERT = FALSE;
		}else{
			si.nMax  = m_nPreview_ViewHeight;		/* 全幅 */
			si.nPage = cy - m_nPreviewBarHeight;			/* 表示域の桁数 */
			si.nPos  = -1 * m_nPreviewVScrollPos;	/* 表示域の一番左の位置 */
			si.nTrackPos = 100;
			m_SCROLLBAR_VERT = TRUE;
		}
		::SetScrollInfo( m_hwndVScrollBar, SB_CTL, &si, TRUE );
	}

	/* 印刷プレビュー 水平スクロールバーウィンドウハンドル */
	if( nullptr != m_hwndHScrollBar ){
		/* 水平スクロールバー */
		SCROLLINFO	si{};
		si.cbSize = sizeof( si );
		si.fMask = SIF_ALL | SIF_DISABLENOSCROLL;
		si.nMin  = 0;

		if( m_nPreview_ViewWidth <= cx ){
			si.nMax  = cx;							/* 全幅 */
			si.nPage = cx;							/* 表示域の桁数 */
			si.nPos  = m_nPreviewHScrollPos;		/* 表示域の一番左の位置 */
			si.nTrackPos = 0;
			m_SCROLLBAR_HORZ = FALSE;
		}else{
			si.nMax  = m_nPreview_ViewWidth;		/* 全幅 */
			si.nPage = cx;							/* 表示域の桁数 */
			si.nPos  = m_nPreviewHScrollPos;		/* 表示域の一番左の位置 */
			si.nTrackPos = 100;
			m_SCROLLBAR_HORZ = TRUE;
		}
		::SetScrollInfo( m_hwndHScrollBar, SB_CTL, &si, TRUE );
	}
	return;
}

/*! 印刷／プレビュー 行描画
	@param[in] nIndent 行頭折り返しインデント桁数

	@date 2006.08.14 Moca   折り返しインデントが印刷時に反映されるように
	@date 2007.08    kobake 機械的にUNICODE化
	@date 2007.12.12 kobake 全角フォントが反映されていない問題を修正
*/
CColorStrategy* CPrintPreview::Print_DrawLine(
	HDC				hdc,
	POINT			ptDraw, //!< 描画座標。HDC内部単位。
	const wchar_t*	pLine,
	int				nDocLineLen,
	int				nLineStart,
	int				nLineLen,
	CLayoutInt		nIndent,  // 2006.08.14 Moca 追加
	const CLayout*	pcLayout,	//!< 色付用Layout
	CColorStrategy*	pStrategyStart
)
{
	if (nLineLen == 0) {
		return pStrategyStart;
	}

	/*	pLineをスキャンして、半角文字は半角文字でまとめて、全角文字は全角文字でまとめて描画する。
	*/

	//文字間隔
	int nDx = m_pPrintSetting->m_nPrintFontWidth;
	int space = m_pLayoutMgr_Print->GetCharSpacing(); // 0

	//タブ幅取得
//	CLayoutInt nTabSpace = m_pParentWnd->GetDocument()->m_cLayoutMgr.GetTabSpace(); //	Sep. 23, 2002 genta LayoutMgrの値を使う
	CLayoutXInt nTabSpace = m_pLayoutMgr_Print->GetTabSpace();	// docから自分のLayoutMgrに変更

	CLayoutInt tabPadding = CLayoutInt(m_pLayoutMgr_Print->GetWidthPerKeta() - 1); //LayoutInt == 1描画単位

	//文字間隔配列を生成
	std::vector<int> vDxArray;
	const int* pDxArray = CTextMetrics::GenerateDxArray(
		&vDxArray,
		pLine + nLineStart,
		nLineLen,
		nDx,
		(Int)nTabSpace,
		(Int)nIndent,
		space
	);

	int nBgnLogic = nLineStart;	// TABを展開する前のバイト数で、pLineの何バイト目まで描画したか？
	int iLogic;					// pLineの何文字目をスキャン？
	CLayoutInt nLayoutX = nIndent;	// TABを展開した後のバイト数で、テキストの何バイト目まで描画したか？

	//文字種判定フラグ
	int nKind     = 0; //0:半角 1:全角 2:タブ
	int nKindLast = 2; //直前のnKind状態

	// 色設定	2012-03-07 ossan
	CStringRef cStringLine( pLine, nDocLineLen );
	CColorStrategy* pStrategy = pStrategyStart;
	// 2014.12.30 色はGetColorStrategyで次の色になる前に取得する必要がある
	int nColorIdx = ToColorInfoArrIndex( pStrategy ? pStrategy->GetStrategyColor() : COLORIDX_TEXT );

	for( iLogic = nLineStart; iLogic < nLineStart + nLineLen; 
			++iLogic, nKindLast = nKind ){
		//文字の種類
		if(pLine[iLogic]==WCODE::TAB){
			nKind = 2;
		}
		else if(0 == WCODE::GetFontNo(pLine[iLogic])){
			nKind = 0;
		}
		else{
			nKind = 1;
		}

		bool bChange = false;
		pStrategy = pcLayout ? GetColorStrategy(cStringLine, iLogic, pStrategy, bChange) : nullptr;

		// タブ文字出現 or 文字種(全角／半角)の境界 or 色指定の境界
		if (nKind != nKindLast || bChange) {
			//iLogicの直前までを描画
			if ( 0 < iLogic - nBgnLogic ) {
				Print_DrawBlock(
					hdc,
					ptDraw,		//!< 描画座標。HDC内部単位。
					pLine + nLineStart,
					iLogic - nBgnLogic,
					nKindLast,
					pcLayout,	//!< 色設定用Layout
					nColorIdx,
					nBgnLogic - nLineStart,
					nLayoutX,
					nDx,
					pDxArray
				);

				//桁進め
				if (nKindLast == 2) {
					nLayoutX += ( nTabSpace + tabPadding - (nLayoutX + tabPadding) % nTabSpace )
						+ nTabSpace * (iLogic - nBgnLogic - 1);
					}
				else{
					int		nIncrement = 0;
					for (int i = nBgnLogic - nLineStart; i < iLogic - nLineStart; i++) {
						nIncrement += pDxArray[i];
					}
					nLayoutX += nIncrement;
				}
				//ロジック進め
				nBgnLogic = iLogic;
			}
			if( bChange ){
				// 次のブロックの色
				nColorIdx = ToColorInfoArrIndex( pStrategy ? pStrategy->GetStrategyColor() : COLORIDX_TEXT );
			}
		}
	}

	//残りを描画
	if (0 < nLineStart + nLineLen - nBgnLogic) {
		Print_DrawBlock(
			hdc,
			ptDraw,		//!< 描画座標。HDC内部単位。
			pLine + nLineStart,
			nLineStart + nLineLen - nBgnLogic,
			nKindLast,
			pcLayout,	//!< 色設定用Layout
			nColorIdx,
			nBgnLogic - nLineStart,
			nLayoutX,
			nDx,
			pDxArray
		);
	}

	//フォントを元 (半角) に戻す
	::SelectObject( hdc, m_hFontHan );

	//色を元に戻す	2012-03-07 ossan
	if (pcLayout) {
		int textColorIndex = ToColorInfoArrIndex(COLORIDX_TEXT);
		if (-1 != textColorIndex) {
			const ColorInfo& info = m_pParentWnd->GetDocument()->m_cDocType.GetDocumentAttribute().m_ColorInfoArr[textColorIndex];
			::SetTextColor(hdc, info.m_sColorAttr.m_cTEXT);
//			::SetBkColor(hdc, info.m_colBACK);
		}
	}

	return pStrategy;
}

/*! 印刷／プレビュー ブロック描画
	@param[in] 

	@date 2013.05.01 Uchi Print_DrawLineから切り出し
*/
void CPrintPreview::Print_DrawBlock(
	HDC				hdc,
	POINT			ptDraw,		//!< 描画座標。HDC内部単位。
	const wchar_t*	pPhysicalLine,
	int				nBlockLen,	// iLogic - nBgnLogic
	int				nKind,
	const CLayout*	pcLayout,	//!< 色設定用Layout
	int				nColorIdx,
	int				nBgnPhysical,	// nBgnLogic - nLineStart
	CLayoutInt		nLayoutX,
	[[maybe_unused]] int				nDx,
	const int*		pDxArray
)
{
	if (nKind == 2 && pcLayout == nullptr) {
		// TABはカラーで無ければ印字不要
		return;
	}
	HFONT	hFont = (nKind == 1 ? m_hFontZen : m_hFontHan);
	// 色設定
	if (pcLayout) {
		if (-1 != nColorIdx) {
			const ColorInfo& info = m_pParentWnd->GetDocument()->m_cDocType.GetDocumentAttribute().m_ColorInfoArr[nColorIdx];
			if (nKind == 2 && !info.m_sFontAttr.m_bUnderLine) {
				// TABは下線が無ければ印字不要
				return;
			}
			if (info.m_sFontAttr.m_bBoldFont)
				if (info.m_sFontAttr.m_bUnderLine)	hFont = (nKind == 1 ? m_hFontZen_bu: m_hFontHan_bu);	// 太字、下線
				else					hFont = (nKind == 1 ? m_hFontZen_b : m_hFontHan_b);		// 太字
			else
				if (info.m_sFontAttr.m_bUnderLine)	hFont = (nKind == 1 ? m_hFontZen_u : m_hFontHan_u);		// 下線
			//	else					hFont = (nKind == 1 ? m_hFontZen   : m_hFontHan);		// 標準
			::SetTextColor( hdc, info.m_sColorAttr.m_cTEXT);
//			::SetBkColor( hdc, info.m_colBACK);
		}
	}
	const int charWidth = 1;
	::SelectObject( hdc, hFont );
	::ExtTextOut(
		hdc,
		ptDraw.x + (Int)nLayoutX * charWidth,
		ptDraw.y - ( m_pPrintSetting->m_nPrintFontHeight - (nKind == 1 ? m_nAscentZen : m_nAscentHan) ),
		0,
		nullptr,
		&pPhysicalLine[nBgnPhysical],
		nBlockLen,
		&pDxArray[nBgnPhysical]
	);
}

/*! 指定ロジック位置のCColorStrategyを取得
	@param[in] 

	@date 2013.05.01 Uchi 新規作成
	@date 2014.12.30 Moca 正規表現の違う色が並んでいた場合に色替えできてなかったバグを修正
*/
CColorStrategy* CPrintPreview::GetColorStrategy(
	const CStringRef&	cStringLine,
	int					iLogic,
	CColorStrategy*		pStrategy,
	bool&				bChange
)
{
	if (pStrategy) {
		if (pStrategy->EndColor(cStringLine, iLogic)) {
			pStrategy = nullptr;
			bChange = true;
		}
	}
	if (!pStrategy) {
		for (int i=0; i < m_pool->GetStrategyCount(); i++) {
			if (m_pool->GetStrategy(i)->BeginColor(cStringLine, iLogic)) {
				pStrategy = m_pool->GetStrategy(i);
				bChange = true;
				break;
			}
		}
	}

	return pStrategy;
}

/*	印刷プレビューフォント（半角）を設定する
	typedef struct tagLOGFONT {
	   LONG lfHeight; 
	   LONG lfWidth; 
	   LONG lfEscapement; 
	   LONG lfOrientation; 
	   LONG lfWeight; 
	   BYTE lfItalic; 
	   BYTE lfUnderline; 
	   BYTE lfStrikeOut; 
	   BYTE lfCharSet; 
	   BYTE lfOutPrecision; 
	   BYTE lfClipPrecision; 
	   BYTE lfQuality; 
	   BYTE lfPitchAndFamily; 
	   WCHAR lfFaceName[LF_FACESIZE]; 
	} LOGFONT;
*/
void CPrintPreview::SetPreviewFontHan( const LOGFONT* lf )
{
	m_lfPreviewHan = *lf;

	//	PrintSettingからコピー
	m_lfPreviewHan.lfHeight			= m_pPrintSetting->m_nPrintFontHeight;
	m_lfPreviewHan.lfWidth	= 0;
	wcscpy(m_lfPreviewHan.lfFaceName, m_pPrintSetting->m_szPrintFontFaceHan);
}

void CPrintPreview::SetPreviewFontZen( const LOGFONT* lf )
{
	m_lfPreviewZen = *lf;
	//	PrintSettingからコピー
	m_lfPreviewZen.lfHeight	= m_pPrintSetting->m_nPrintFontHeight;
	m_lfPreviewZen.lfWidth	= 0;
	wcscpy(m_lfPreviewZen.lfFaceName, m_pPrintSetting->m_szPrintFontFaceZen );
}

int CALLBACK CPrintPreview::MyEnumFontFamProc(
	ENUMLOGFONT*	pelf,		// pointer to logical-font data
	[[maybe_unused]] NEWTEXTMETRIC*	pntm,		// pointer to physical-font data
	[[maybe_unused]] int				nFontType,	// type of font
	LPARAM			lParam 		// address of application-defined data
)
{
	CPrintPreview* pCPrintPreview = reinterpret_cast<CPrintPreview*>(lParam);
	if( 0 == wcscmp( pelf->elfLogFont.lfFaceName, pCPrintPreview->m_pPrintSetting->m_szPrintFontFaceHan ) ){
		pCPrintPreview->SetPreviewFontHan(&pelf->elfLogFont);
	}
	if( 0 == wcscmp( pelf->elfLogFont.lfFaceName, pCPrintPreview->m_pPrintSetting->m_szPrintFontFaceZen ) ){
		pCPrintPreview->SetPreviewFontZen(&pelf->elfLogFont);
	}

	return 1;
}

// 印刷用フォントを作成する
void CPrintPreview::CreateFonts( HDC hdc )
{
	LOGFONT	lf;
	TEXTMETRIC	tm;

	// 印刷用半角フォントを作成 -> m_hFontHan
	m_lfPreviewHan.lfHeight	= m_pPrintSetting->m_nPrintFontHeight;
	m_lfPreviewHan.lfWidth = 0;
	wcscpy( m_lfPreviewHan.lfFaceName, m_pPrintSetting->m_szPrintFontFaceHan );
	m_hFontHan	= CreateFontIndirect( &m_lfPreviewHan );
	if (m_pPrintSetting->m_bColorPrint) {
		lf = m_lfPreviewHan;	lf.lfWeight = FW_BOLD;
		m_hFontHan_b	= CreateFontIndirect( &lf );		// 太字
		lf = m_lfPreviewHan;							lf.lfUnderline = true;
		m_hFontHan_u	= CreateFontIndirect( &lf );		// 下線
		lf = m_lfPreviewHan;	lf.lfWeight = FW_BOLD;	lf.lfUnderline = true;
		m_hFontHan_bu	= CreateFontIndirect( &lf );		// 太字、下線
	}
#ifdef _DEEBUG
	else {
		m_hFontHan_b  = m_hFontHan_u  = m_hFontHan_bu = NULL;
	}
#endif
	// 半角文字のアセント（文字高）を取得
	::SelectObject( hdc, m_hFontHan );
	::GetTextMetrics( hdc, &tm );
	m_nAscentHan = tm.tmAscent;

	// 印刷用全角フォントを作成 -> m_hFontZen
	if (wcscmp(m_pPrintSetting->m_szPrintFontFaceHan, m_pPrintSetting->m_szPrintFontFaceZen)) {
		m_lfPreviewZen.lfHeight	= m_pPrintSetting->m_nPrintFontHeight;
		m_lfPreviewZen.lfWidth	= 0;
		wcscpy( m_lfPreviewZen.lfFaceName, m_pPrintSetting->m_szPrintFontFaceZen );
		m_hFontZen	= CreateFontIndirect( &m_lfPreviewZen );
		if (m_pPrintSetting->m_bColorPrint) {
			lf = m_lfPreviewZen;	lf.lfWeight = FW_BOLD;
			m_hFontZen_b	= CreateFontIndirect( &lf );		// 太字
			lf = m_lfPreviewZen;							lf.lfUnderline = true;
			m_hFontZen_u	= CreateFontIndirect( &lf );		// 下線
			lf = m_lfPreviewZen;	lf.lfWeight = FW_BOLD;	lf.lfUnderline = true;
			m_hFontZen_bu	= CreateFontIndirect( &lf );		// 太字、下線
		}
#ifdef _DEEBUG
		else {
			m_hFontHan_b  = m_hFontHan_u  = m_hFontHan_bu = NULL;
		}
#endif
		// 全角文字のアセント（文字高）を取得
		::SelectObject( hdc, m_hFontZen );
		::GetTextMetrics( hdc, &tm );
		m_nAscentZen = tm.tmAscent;
	}
	else {
		// 半角全角同じフォント
		m_hFontZen		= m_hFontHan;
		m_hFontZen_b	= m_hFontHan_b;		// 太字
		m_hFontZen_u	= m_hFontHan_u;		// 下線
		m_hFontZen_bu	= m_hFontHan_bu;	// 太字、下線
		m_nAscentZen	= m_nAscentHan;		// 全角文字のアセント
	}
}

// 印刷用フォントを破棄する
void CPrintPreview::DestroyFonts()
{
	if (m_hFontZen != m_hFontHan) {
		::DeleteObject( m_hFontZen );
		if (m_hFontZen_b) {
			::DeleteObject( m_hFontZen_b );
			::DeleteObject( m_hFontZen_u );
			::DeleteObject( m_hFontZen_bu );
		}
	}
	::DeleteObject( m_hFontHan );
	if (m_hFontHan_b) {
		::DeleteObject( m_hFontHan_b );
		::DeleteObject( m_hFontHan_u );
		::DeleteObject( m_hFontHan_bu );
	}
#ifdef _DEEBUG
	m_hFontHan = m_hFontHan_b = m_hFontHan_u = m_hFontHan_bu =
	m_hFontZen = m_hFontZen_b = m_hFontZen_u = m_hFontZen_bu = NULL;
#endif
}
