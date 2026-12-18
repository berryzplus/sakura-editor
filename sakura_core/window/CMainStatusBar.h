/*! @file */
/*
	Copyright (C) 2008, kobake
	Copyright (C) 2018-2026, Sakura Editor Organization

	SPDX-License-Identifier: Zlib
*/
#ifndef SAKURA_CMAINSTATUSBAR_E2FC11D7_4513_4F96_BDCC_E9B278ED0718_H_
#define SAKURA_CMAINSTATUSBAR_E2FC11D7_4513_4F96_BDCC_E9B278ED0718_H_
#pragma once

#include "doc/CDocListener.h"
#include "env/CSakuraEnvironment.h"	//env::ShareDataClient
#include "window/CCustomizedWnd.hpp"

class CEditWnd;

/*!
 * @brief ステータスバー
 */
class CMainStatusBar final : public CCustomizedWnd, public env::ShareDataClient, public CDocListenerEx {
private:
	using Base = CCustomizedWnd;
	using Me = CMainStatusBar;

public:
	static std::wstring UnicodeToHex(ECodeType eCodeType, std::wstring_view wide, const CommonSetting_Statusbar& sStatusbar);

	//作成・破棄
	explicit CMainStatusBar(CEditWnd* pOwner);

	void CreateStatusBar();		// ステータスバー作成
	void DestroyStatusBar();		/* ステータスバー破棄 */

	void SendStatusMessage2( const WCHAR* msg );	//	Jul. 9, 2005 genta メニューバー右端には出したくない長めのメッセージを出す

	/*!	SendStatusMessage2()が効き目があるかを予めチェック
		@date 2005.07.09 genta
		@note もしSendStatusMessage2()でステータスバー表示以外の処理を追加
		する場合にはここを変更しないと新しい場所への出力が行われない．
		
		@sa SendStatusMessage2
	*/
	bool SendStatusMessage2IsEffective() const
	{
		return nullptr != m_hwndStatusBar;
	}

	//取得
	HWND GetStatusHwnd() const{ return m_hwndStatusBar; }
	HWND GetProgressHwnd() const{ return m_hwndProgressBar; }

	//設定
	bool SetStatusText(int nIndex, int nOption, const WCHAR* pszText, size_t textLen = SIZE_MAX);
	void ShowProgressBar(bool bShow) const;

	LRESULT DispatchEvent(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) override;

	void	OnDestroy(HWND hWnd) override;
	void	OnDrawItem(HWND hWnd, const DRAWITEMSTRUCT* pdis);
	LRESULT	OnNotify(HWND hWnd, int idFrom, NMHDR* pNMHDR);
	void	OnMenuSelect(HWND hWnd, HMENU hMenu, int item, HMENU hMenuPopup, UINT flags);

private:
	CEditWnd*	m_pOwner;
	HWND		m_hwndStatusBar = nullptr;
	HWND		m_hwndProgressBar = nullptr;
};

#endif /* SAKURA_CMAINSTATUSBAR_E2FC11D7_4513_4F96_BDCC_E9B278ED0718_H_ */
