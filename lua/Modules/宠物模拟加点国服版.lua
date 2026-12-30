-------------------------------------------------------------------------------------
-------------------------------------------------------------------------------------
--ahsin做的：宠物模拟加点国服版 for cg2dre cn版专用
--版本：20261231
--本lua必须运行在m佬的新框架下
--首发论坛 www.cnmlb.com 获取最新版本

--由于功能比较丰富，免费分享归免费。过来b站点个赞、一键三连不过分吧？
--https://space.bilibili.com/21127109
--qq群：85199642

--本lua只支持cgmsv+新框架，不然100%跑不起来
-------------------------------------------------------------------------------------
-------------------------------------------------------------------------------------

local 宠物模拟加点国服版 = ModuleBase:createModule('宠物模拟加点国服版')
function 宠物模拟加点国服版:onLoad()
    self:logInfo('load')
	lua装载通知系统(true)
	self:regCallback('ProtocolOnRecv',Func.bind(self.封包触发,self),'petSIM')
end
local 最高模拟等级 = 999

function 宠物模拟加点国服版:封包触发(fd,封包头,封包体)
    local player = tonumber(Protocol.GetCharByFd(fd))
	local petslot = tonumber(封包体[1]) or false
	if not petslot then
		Protocol.Send(player,'petSIMerr')--当前位置没有宠物
		NLG.SystemMessage(player,'当前位置没有宠物、或者出错了，请重试。')
		return 1
	end
	local petindex = Char.GetPet(player,petslot) or false
	if petindex then
		local petname = Char.GetData(petindex,CONST.对象_名字)
		local petlevel = Char.GetData(petindex,CONST.对象_等级)
		local pethp = Char.GetData(petindex,CONST.对象_体力)
		local petstr = Char.GetData(petindex,CONST.对象_力量)
		local petdef = Char.GetData(petindex,CONST.对象_强度)
		local petspd = Char.GetData(petindex,CONST.对象_速度)
		local petmp = Char.GetData(petindex,CONST.对象_魔法)
		local hprank = Pet.GetArtRank(petindex,CONST.宠档_体成)
		local strrank = Pet.GetArtRank(petindex,CONST.宠档_力成)
		local defrank = Pet.GetArtRank(petindex,CONST.宠档_强成)
		local spdrank = Pet.GetArtRank(petindex,CONST.宠档_敏成)
		local mprank = Pet.GetArtRank(petindex,CONST.宠档_魔成)
		Protocol.Send(player,'petSIM',petname,from62to10(petlevel),from62to10(最高模拟等级),from62to10(pethp),from62to10(petstr),from62to10(petdef),from62to10(petspd),from62to10(petmp),from62to10(hprank),from62to10(strrank),from62to10(defrank),from62to10(spdrank),from62to10(mprank))
	else
		Protocol.Send(player,'petSIMerr')--当前位置没有宠物
		NLG.SystemMessage(player,'当前位置没有宠物、或者出错了，请重试。')
	end
	return 1
end


local num62Tbl = {
    '0','1','2','3','4','5','6','7','8','9',
    'a','b','c','d','e','f','g','h','i','j',
    'k','l','m','n','o','p','q','r','s','t',
    'u','v','w','x','y','z','A','B','C','D',
    'E','F','G','H','I','J','K','L','M','N',
    'O','P','Q','R','S','T','U','V','W','X',
    'Y','Z'
}

function from10to62(num)
    if num == nil or tonumber(num) == 0 then return '0' end
    num = tonumber(num)
    local num62 = ''
    while num > 0 do
        local remainder = num % 62
        num62 = num62Tbl[remainder + 1] .. num62
        num = math.floor(num / 62)
    end
    return num62
end
function from62to10(num62)
	if num62 == nil then
		return nil
	end
	local num = 0
	num62 = tostring(num62)
	local len = #num62
	for i= 1,len do
		local key = num62:sub(i,i)
		local idx=-1
		for j=1,#num62Tbl do
			if num62Tbl[j] == key then
				idx = j
				break
			end
		end
		num = num * 62 + idx - 1
	end
	return num
end

function lua装载通知系统(类型)
	local 系统信息 = debug.getinfo(1,'S') or '获取文件名失败'
	local 本lua文件名 = 系统信息.source:sub(2) or '获取文件名失败'
	local players = NLG.GetPlayer() or false
	if type(players) == 'table' then
		for 表头,player in pairs(players) do
			if Char.IsPlayer(player) then
				if Char.GetData(player,CONST.对象_GM) == 1 then--通知所有gm
					if 类型 then
						NLG.SystemMessage(player,本lua文件名..' 插入')
					else
						NLG.SystemMessage(player,本lua文件名..' 拔出')
					end
				end
			end
		end
	end
end

function 宠物模拟加点国服版:onUnload()
    self:logInfo('unload')
	lua装载通知系统(false)
end

return 宠物模拟加点国服版